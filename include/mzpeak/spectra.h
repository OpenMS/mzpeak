/*

This file is part of the mzpeak.h project.  It is subject to the
license specified in the LICENSE file which can be found in the
top-level directory of this repository.

*/

#pragma once

#include <set>
#include <vector>

#include "mzpeak/spectrum.h"
#include "mzpeak/util/enumerable_proxy.h"

// Forward declarations:
namespace MzPeak::Util {
class Manager;
class Parquet;
} // namespace MzPeak::Util

namespace MzPeak {

/**
 * Access all spectra in a MzPeak file.
 */
class Spectra final
    : public Util::EnumerableProxy<Spectrum, std::shared_ptr<Spectrum>> {
public:
  /**
   * Return the default set of arrays that are fetched for each spectra.
   */
  static const std::set<Schema::PSI::ArrayType>& default_arrays();

  /// Low-level constructor from a Parquet file.
  explicit Spectra(std::shared_ptr<Util::Manager>, std::shared_ptr<Util::Parquet>);

  /// Destructor.
  ~Spectra();

  /**
   * Access the list of projected dimensions.
   */
  const std::vector<Data::ArrayIndex::Dimension>& dimensions() const;

  /**
   * Set which dimensions are loaded from data files.
   */
  void dimensions(const std::vector<Data::ArrayIndex::Dimension>&);

private:
  class Impl;
  std::unique_ptr<Impl> impl_;

  // Function to fetch a specific spectrum.
  std::shared_ptr<Spectrum> fetch(uint64_t);
};

} // namespace MzPeak
