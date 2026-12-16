/*

This file is part of the mzpeak.h project.  It is subject to the
license specified in the LICENSE file which can be found in the
top-level directory of this repository.

*/

#include <memory>
#include <vector>

#include "mzpeak/data/encoding.h"
#include "mzpeak/spectrum.h"
#include "mzpeak/util/manager.h"

namespace MzPeak {

/******************************************************************************/
struct Spectrum::Impl {
  Impl(uint64_t index,
       std::shared_ptr<Util::Manager> manager,
       uint8_t ms_level,
       std::optional<double> scan_time)
      : index_(index)
      , manager_(manager)
      , ms_level_(ms_level)
      , scan_time_(scan_time)
      , scans_()
      , mz_()
      , intensity_()
  {
  }

  uint64_t index_;
  std::shared_ptr<Util::Manager> manager_;
  uint8_t ms_level_;
  std::optional<double> scan_time_;

  std::optional<Metadata::Scans> scans_;
  std::vector<double> mz_;
  std::vector<float> intensity_;
};

/******************************************************************************/
Spectrum::Spectrum(uint64_t index,
                   std::shared_ptr<Util::Manager> manager,
                   std::shared_ptr<Data::Signals> signals,
                   const Metadata::Spectra::Metadata& metadata,
                   std::shared_ptr<Util::Slice> slice)
    : impl_(std::make_unique<Impl>(index,
                                   std::move(manager),
                                   metadata.ms_level.value_or(0),
                                   metadata.scan_time))
{
  Data::Encoding::Decoder<double> decoder(
      signals, std::move(slice), Util::DeltaEstimator<double>(metadata.delta_model));

  /// FIXME: This needs to be generic somehow.

  for (auto& dim : signals->dimensions()) {
    if (dim.array_type == Schema::PSI::ArrayType::Mz) {
      decoder.decimal(dim, impl_->mz_);
    } else if (dim.array_type == Schema::PSI::ArrayType::Intensity) {
      decoder.decimal(dim, impl_->intensity_);
    } else {
      // FIXME: should we throw an exception here?
      continue;
    }
  }
}

/******************************************************************************/
Spectrum::~Spectrum() = default;

/******************************************************************************/
const std::vector<double>& Spectrum::mz() const { return impl_->mz_; }

/******************************************************************************/
const std::vector<float>& Spectrum::intensity() const { return impl_->intensity_; }

/******************************************************************************/
uint8_t Spectrum::ms_level() const { return impl_->ms_level_; }

/******************************************************************************/
double Spectrum::scan_time()
{
  if (impl_->scan_time_.has_value()) {
    return impl_->scan_time_.value();
  } else {
    auto raw = scans().raw();

    if (!raw.scan_start_time.empty()) {
      impl_->scan_time_ = raw.scan_start_time.front();
      return impl_->scan_time_.value();
    } else {
      return {};
    }
  }
}

/******************************************************************************/
const Metadata::Scans& Spectrum::scans()
{
  using namespace Schema;

  if (impl_->scans_.has_value()) {
    return impl_->scans_.value();
  } else {
    auto file =
        impl_->manager_->find_file(EntityType::Spectrum, DataKind::Type::Scans);

    if (file == impl_->manager_->files().end()) {
      // No scans.
      impl_->scans_ = Metadata::Scans();
      return impl_->scans_.value();
    }

    impl_->scans_ = Metadata::Scans(impl_->manager_->parquet(*file), impl_->index_);
    return impl_->scans_.value();
  }
}

} // namespace MzPeak
