/*

This file is part of the mzpeak.h project.  It is subject to the
license specified in the LICENSE file which can be found in the
top-level directory of this repository.

*/

#include <memory>

#include "mzpeak/data/signals.h"
#include "mzpeak/metadata/spectra.h"
#include "mzpeak/spectra.h"
#include "mzpeak/spectrum.h"

namespace MzPeak {

/******************************************************************************/
static const std::set<Schema::PSI::ArrayType> default_array_set = {
    Schema::PSI::ArrayType::Mz, Schema::PSI::ArrayType::Intensity};

/******************************************************************************/
class Spectra::Impl final {
public:
  Impl(std::shared_ptr<Util::Manager> manager,
       std::shared_ptr<Util::Parquet> parquet)
      : manager_(std::move(manager))
      , signals_(std::make_shared<Data::Signals>(manager_, std::move(parquet)))
      , metadata_(manager_)
  {
    signals_->dimensions(default_array_set);
  }

  std::shared_ptr<Util::Manager> manager_;
  std::shared_ptr<Data::Signals> signals_;
  Metadata::Spectra metadata_;
};

/******************************************************************************/
const std::set<Schema::PSI::ArrayType>& Spectra::default_arrays()
{
  return default_array_set;
}

/******************************************************************************/
Spectra::Spectra(std::shared_ptr<Util::Manager> manager,
                 std::shared_ptr<Util::Parquet> parquet)
    : EnumerableProxy()
    , impl_(std::make_unique<Impl>(std::move(manager), std::move(parquet)))
{
  resize(impl_->signals_->record_count());
}

/******************************************************************************/
Spectra::~Spectra() = default;

/******************************************************************************/
const std::vector<Data::ArrayIndex::Dimension>& Spectra::dimensions() const
{
  return impl_->signals_->dimensions();
}

/******************************************************************************/
void Spectra::dimensions(const std::vector<Data::ArrayIndex::Dimension>& dims)
{
  impl_->signals_->dimensions(dims);
}

/******************************************************************************/
std::shared_ptr<Spectrum> Spectra::fetch(uint64_t index)
{
  auto slice = impl_->signals_->fetch(index);

  if (!slice.has_value()) {
    throw InvalidIteratorError("no spectrum with ID: " + std::to_string(index));
  }

  const Metadata::Spectra::Metadata& md = impl_->metadata_.get(index);

  return std::shared_ptr<Spectrum>(new Spectrum(
      index, impl_->manager_, impl_->signals_, md, std::move(slice.value())));
}

} // namespace MzPeak
