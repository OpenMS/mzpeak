/*

This file is part of the mzpeak.h project.  It is subject to the
license specified in the LICENSE file which can be found in the
top-level directory of this repository.

*/

#include <arrow/record_batch.h>
#include <memory>
#include <parquet/arrow/reader.h>
#include <print>

#include "mzpeak/data/array_index.h"
#include "mzpeak/data/signals.h"
#include "mzpeak/util/cache.h"
#include "mzpeak/util/executor.h"
#include "mzpeak/util/planner.h"
#include "mzpeak/util/projection.h"
#include "mzpeak/util/slice.h"

namespace MzPeak::Data {

/******************************************************************************/
static constexpr std::size_t estimated_rec_size = 1024 * 1024;

/******************************************************************************/
class Signals::Impl final {
public:
  Impl(std::shared_ptr<Util::Manager> manager,
       std::shared_ptr<Util::Parquet> parquet)
      : parquet_(std::move(parquet))
      , array_index_(parse_array_index())
      , cache_(parquet_,
               id_column(),
               Util::Projection{},
               manager->signal_data_cache_size(),
               estimated_rec_size)
  {
  }

  std::shared_ptr<ArrayIndex> parse_array_index() const;

  /// Return the primary key column.
  Schema::Column id_column() const;

  /// Update the projected dimensions.
  void dimensions(const std::vector<Data::ArrayIndex::Dimension>&);

  /// Access the list of projected dimensions.
  const std::vector<Data::ArrayIndex::Dimension>& dimensions() const
  {
    return dims_;
  }

  /// Fetch a record from the cache.
  std::optional<std::shared_ptr<Util::Slice>> fetch(int64_t pkey)
  {
    return cache_.fetch(pkey);
  }

public:
  std::shared_ptr<Util::Parquet> parquet_;
  std::shared_ptr<ArrayIndex> array_index_;

private:
  std::vector<Data::ArrayIndex::Dimension> dims_;
  Util::Cache cache_;
};

/******************************************************************************/
std::shared_ptr<ArrayIndex> Signals::Impl::parse_array_index() const
{
  Util::Parquet::file_metadata_t fmd(parquet_->file_metadata());
  EntityType entity_type = parquet_->index_file().entity_type();

  std::string num_key(entity_type.metadata_count_key());
  std::optional<std::size_t> num_entities(parquet_->kv_size_t(fmd, num_key));

  std::string index_key(entity_type.array_index_name());
  auto index_str(parquet_->kv_string(fmd, index_key));
  if (!index_str.has_value()) throw InvalidFormatError("missing array_index");

  namespace json = boost::json;
  boost::system::error_code ec;
  json::value v(json::parse(index_str.value()));
  if (ec) throw MzPeak::JsonError(ec.message());

  if (v.is_object()) {
    auto ai = std::make_shared<ArrayIndex>(entity_type, v.as_object());
    ai->num_entities(num_entities);
    return ai;
  } else {
    throw JsonError("array_index should be a JSON object");
  }
}

/******************************************************************************/
void Signals::Impl::dimensions(const std::vector<Data::ArrayIndex::Dimension>& dims)
{
  Util::Projection proj;
  const auto& groups = parquet_->groups();

  for (const auto& dim : dims) {
    for (const auto& entry : dim.entries) {
      if (auto col = array_index_->entry_column(*groups, entry); col.has_value()) {
        proj.project(col.value());
      } else {
        /// FIXME: Should warn or throw error?
        std::println(stderr, "failed to project column for entry: {}",
                     entry.array_name);
      }
    }
  }

  dims_ = dims;
  cache_.projection(proj);
}

/******************************************************************************/
Schema::Column Signals::Impl::id_column() const
{
  auto entity_type = array_index_->entity_type();
  auto field_name = entity_type.index_column_name();
  auto index_field = parquet_->field(array_index_->prefix(), field_name);

  if (!index_field.has_value()) {
    throw InvalidFormatError("parquet file is missing the index column: " +
                             field_name);
  }

  return index_field.value();
}

/******************************************************************************/
Signals::Signals(std::shared_ptr<Util::Manager> manager,
                 std::shared_ptr<Util::Parquet> parquet)
    : impl_(std::make_unique<Impl>(std::move(manager), std::move(parquet)))
{
}

/******************************************************************************/
Signals::~Signals() = default;

/******************************************************************************/
const std::shared_ptr<ArrayIndex>& Signals::array_index() const
{
  return impl_->array_index_;
}

/******************************************************************************/
std::size_t Signals::record_count() const
{
  auto ne(impl_->array_index_->num_entities());
  if (ne.has_value()) return *ne;

  // The first column should be the index.
  //
  // FIXME: Is there a better way to do this?
  // const Schema::ArrayIndex::Column& index(impl_->array_index_.columns()[0]);
  // std::optional<int> col_idx(impl_->array_index_.column_index(index));
  // if (!col_idx.has_value()) throw ParquetError("missing column: " + index.path);
  //
  // std::optional<Util::Parquet::Stats> stats(
  //     impl_->parquet_->statistics(-1, *col_idx));
  //
  // if (stats.has_value()) {
  //   auto tptr(Util::parquet_statistics_cast<Schema::PSI::DataType::Int64>(
  //       *stats->column, *stats->stats));
  //
  //   return tptr->max();
  // }

  // FIXME: Should we scan the file at this point?
  throw InvalidFormatError("no num_entities cache and no column statistics!");
}

/******************************************************************************/
const std::vector<Data::ArrayIndex::Dimension>& Signals::dimensions() const
{
  return impl_->dimensions();
}

/******************************************************************************/
void Signals::dimensions(const std::vector<Data::ArrayIndex::Dimension>& dims)
{
  impl_->dimensions(dims);
}

/******************************************************************************/
void Signals::dimensions(const std::set<Schema::PSI::ArrayType>& arrays)
{
  std::vector<Data::ArrayIndex::Dimension> dims =
      impl_->array_index_->dimensions() |
      std::views::filter([&](auto& d) { return arrays.contains(d.array_type); }) |
      std::ranges::to<std::vector<Data::ArrayIndex::Dimension>>();

  // Sort so that arrays with buffer priority come first.
  std::ranges::sort(dims, [](auto& a, auto& b) {
    if (a.array_type == b.array_type) return a.buffer_priority > b.buffer_priority;
    return a.array_type < b.array_type;
  });

  // Remove duplicates (on buffer priority).
  const auto to_erase = std::ranges::unique(dims, [](const auto& a, const auto& b) {
    return a.array_type == b.array_type;
  });

  dims.erase(to_erase.begin(), to_erase.end());
  impl_->dimensions(dims);
}

/******************************************************************************/
std::optional<Schema::Column> Signals::column(std::string_view name) const
{
  return impl_->parquet_->field(impl_->array_index_->prefix(), name);
}

/******************************************************************************/
std::optional<Schema::Column> Signals::column(const ArrayIndex::Entry& entry) const
{
  return impl_->array_index_->entry_column(*impl_->parquet_->groups(), entry);
}

/******************************************************************************/
std::optional<Schema::Column> Signals::column(const ArrayIndex::Dimension& dim,
                                              Schema::BufferFormat format) const
{
  return dim.entry_with(format).and_then(
      [this](const auto& entry) { return column(entry); });
}

/******************************************************************************/
std::optional<std::shared_ptr<Util::Slice>> Signals::fetch(int64_t primary_key)
{
  return impl_->fetch(primary_key);
}

} // namespace MzPeak::Data
