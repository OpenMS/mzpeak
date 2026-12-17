/*

This file is part of the mzpeak.h project.  It is subject to the
license specified in the LICENSE file which can be found in the
top-level directory of this repository.

*/

#include <arrow/util/key_value_metadata.h>
#include <boost/program_options.hpp>
#include <charconv>
#include <iostream>
#include <memory>
#include <print>
#include <ranges>

#include "mzpeak.h"
#include "mzpeak/schema/group.h"
#include "mzpeak/util/manager.h" // IWYU pragma: keep
#include "mzpeak/util/parquet.h" // IWYU pragma: keep

/******************************************************************************/
namespace po = boost::program_options;

/******************************************************************************/
std::pair<std::size_t, std::size_t> parse_ids(std::string_view s)
{
  auto to_size_t = [](std::string_view str) -> std::size_t {
    std::size_t n{};
    auto r = std::from_chars(str.data(), str.data() + str.size(), n);

    if (r.ec != std::errc()) {
      throw MzPeak::Exception("unable to parse --ids, should be N or N,M");
    }

    return n;
  };

  auto pos = s.find(',');

  if (pos != std::string_view::npos) {
    auto n_str = s.substr(0, pos);
    auto m_str = s.substr(pos + 1);

    return std::make_pair<std::size_t, std::size_t>(to_size_t(n_str),
                                                    to_size_t(m_str));
  } else {
    std::size_t n(to_size_t(s));
    std::size_t m = n;
    return std::make_pair<std::size_t, std::size_t>(std::move(n), std::move(m));
  }
}

/******************************************************************************/
std::shared_ptr<MzPeak::Util::Parquet> open_parquet_file(MzPeak::Index& index,
                                                         const std::string& file)
{
  auto it = index.manager()->find_file(file);

  if (it == index.files().end()) {
    std::println(stderr, "file \"{}\" is not in the mzPeak file index", file);
    return nullptr;
  }

  return index.manager()->parquet(*it);
}

/******************************************************************************/
int print_array_index(MzPeak::Index& index, const std::string& file)
{
  auto parquet = open_parquet_file(index, file);
  if (parquet == nullptr) return 1;

  auto fmd = parquet->file_metadata();
  auto et = parquet->index_file().entity_type();
  auto key = et.array_index_name();
  auto json = parquet->kv_string(fmd, key);

  if (!json.has_value()) {
    std::println(stderr, "file has no array_index");
    return 1;
  }

  std::print("{}", json.value());
  return 0;
}

/******************************************************************************/
int print_schema(MzPeak::Index& index, const std::string& file)
{
  auto parquet = open_parquet_file(index, file);
  if (parquet == nullptr) return 1;

  auto schema = parquet->file_metadata()->schema();
  std::println("{}", schema->ToString());
  return 0;
}

/******************************************************************************/
int print_groups(MzPeak::Index& index, const std::string& file)
{
  auto parquet = open_parquet_file(index, file);
  if (parquet == nullptr) return 1;

  auto groups =
      *parquet->groups() | std::views::values | std::ranges::to<std::vector>();
  std::ranges::sort(groups, {}, &MzPeak::Schema::Group::index);

  auto print_group = [](this auto self, std::string_view prefix,
                        const MzPeak::Schema::Group& group) -> void {
    std::println("{}{} [index:{}, fields:{} size:{}]", prefix, group.name(),
                 group.index(), group.fields().size(), group.size());

    auto fields =
        group.fields() | std::views::values | std::ranges::to<std::vector>();
    std::ranges::sort(fields, {}, &MzPeak::Schema::Group::Field::relative_index);

    for (const auto& field : fields) {
      std::string kind("?");
      std::string type("?");

      using enum MzPeak::Schema::Group::Field::Kind;
      switch (field->kind()) {
      case Scalar:
        kind = "scalar";
        break;
      case Group:
        kind = "group";
        break;
      case List:
        kind = "list";
        break;
      case ListOfGroups:
        kind = "list[group]";
        break;
      case Unknown:
        kind = "unknown";
        break;
      }

      if (field->type().has_value()) {
        MzPeak::Util::lift_type(field->type().value(),
                                [&type]<MzPeak::Util::Type T>() {
                                  type = MzPeak::Util::type_traits<T>::name;
                                });
      }

      std::println("{}  | {} [rel_idx:{}, abs_idx: {}, kind: {}, type:{}]", prefix,
                   field->name(), field->relative_index(), field->absolute_index(),
                   kind, type);

      if (auto nested = field->nested(); nested != nullptr) {
        self(std::string(prefix) + "  |   ", *nested);
      }
    }
  };

  for (const auto& s : groups) {
    print_group("", *s);
  }

  return 0;
}

/******************************************************************************/
int print_fmd_kv(MzPeak::Index& index,
                 const std::string& file,
                 std::optional<std::string> key)
{
  auto parquet = open_parquet_file(index, file);
  if (parquet == nullptr) return 1;

  const std::shared_ptr<const arrow::KeyValueMetadata>& kv =
      parquet->file_metadata()->key_value_metadata();

  if (key.has_value()) {
    auto res = kv->Get(*key);

    if (!res.ok()) {
      std::println(stderr, "no such key: {}", *key);
      return 1;
    }

    std::println("{}", res.ValueOrDie());
  } else {
    for (const std::string& kv_key : kv->keys()) {
      std::println("{}", kv_key);
    }
  }

  return 0;
}

/******************************************************************************/
int dump_spectra(MzPeak::Index& index,
                 MzPeak::Index::SpectraSource source,
                 std::optional<std::pair<std::size_t, std::size_t>> ids)
{
  auto spectra = index.spectra(source);

  if (!ids.has_value()) {
    ids = std::make_pair<std::size_t, std::size_t>(0, spectra.size() - 1);
  } else {
    std::println(stderr, "printing spectra IDs {} through {}", ids.value().first,
                 ids.value().second);
  }

  std::size_t begin = std::max(0ul, ids.value().first);
  std::size_t end = std::min(spectra.size(), ids.value().second + 1);

  for (std::size_t spectrum_index : std::views::iota(begin, end)) {
    const auto spectrum = spectra[spectrum_index];
    const auto& mz = spectrum->mz();
    const auto& intensity = spectrum->intensity();

    for (std::size_t row : std::views::iota(0ul, mz.size())) {
      std::println("{},{:.5f},{:.5f}", spectrum_index, mz[row], intensity[row]);
    }
  }

  return 0;
}

/******************************************************************************/
int main(int argc, char* argv[])
{
  try {
    po::options_description desc("Usage: [options] file");

    desc.add_options()("help", "This message");
    desc.add_options()("file", po::value<std::string>(), "mzPeak file");

    desc.add_options()("array-index", po::value<std::string>(),
                       "Print array index for a Parquet file");

    desc.add_options()("schema", po::value<std::string>(), "Print schema details");

    desc.add_options()("groups", po::value<std::string>(),
                       "Print group information");

    desc.add_options()("fmdkv", po::value<std::string>(),
                       "Dump the file meta data kv store");

    desc.add_options()("fmd-key", po::value<std::string>(),
                       "Used with --fmdkv to print the value of the given key");

    desc.add_options()("ids", po::value<std::string>(),
                       "Limit some operations to a single ID or a range of N,M");

    desc.add_options()("spectra", "Print all m/z and intensity values");
    desc.add_options()("peaks",
                       "Like --spectra but read from spectra_peaks.parquet");

    po::positional_options_description pops;
    pops.add("file", 1);

    po::variables_map vmap;
    auto opts =
        po::command_line_parser(argc, argv).options(desc).positional(pops).run();
    po::store(opts, vmap);
    po::notify(vmap);

    if (vmap.count("help")) {
      desc.print(std::cout);
      return 0;
    }

    if (!vmap.count("file")) {
      std::println(stderr, "ERROR: missing mzPeak file");
      return 1;
    }

    MzPeak::Index index = MzPeak::open(vmap["file"].as<std::string>());
    std::optional<std::pair<std::size_t, std::size_t>> ids;

    if (vmap.count("ids")) {
      ids = parse_ids(vmap["ids"].as<std::string>());
    }

    if (vmap.count("array-index")) {
      return print_array_index(index, vmap["array-index"].as<std::string>());
    } else if (vmap.count("schema")) {
      return print_schema(index, vmap["schema"].as<std::string>());
    } else if (vmap.count("groups")) {
      return print_groups(index, vmap["groups"].as<std::string>());
    } else if (vmap.count("fmdkv")) {
      std::optional<std::string> key;

      if (vmap.count("fmd-key")) {
        key = vmap["fmd-key"].as<std::string>();
      }

      return print_fmd_kv(index, vmap["fmdkv"].as<std::string>(), key);
    } else if (vmap.count("spectra")) {
      dump_spectra(index, MzPeak::Index::SpectraSource::Data, ids);
    } else if (vmap.count("peaks")) {
      dump_spectra(index, MzPeak::Index::SpectraSource::Peaks, ids);
    } else {
      std::println("WARN: no command given");
      return 1;
    }

  } catch (const std::exception& e) {
    std::println(stderr, "ERROR: {}", e.what());
    return 1;
  } catch (...) {
    std::println(stderr, "ERROR: unknown error thrown!");
    return 1;
  }

  return 0;
}
