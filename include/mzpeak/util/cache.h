/*

This file is part of the mzpeak project.  It is subject to the license
specified in the LICENSE file which can be found in the top-level
directory of this repository.

*/

#pragma once

#include <cstdint>
#include <memory>

#include "mzpeak/schema/group.h"
#include "mzpeak/util/projection.h"

namespace arrow {
class Array;
} // namespace arrow

namespace MzPeak::Util {

class Parquet;
class Slice;

/**
 * Automatically cache records from Parquet by reading them in bulk.
 */
class Cache final {
public:
  /// Record ID type.
  using recid_t = uint64_t;

  /// Cache value type.
  using value_t = std::shared_ptr<Slice>;

  /**
   * Constructor.
   *
   * @param parquet The table to fetch records from.
   * @param id_column The column that contains record IDs.
   * @param projection Which columns to fetch.
   * @param max_size The maximum size of the cache.
   * @param per_record_estimate The estimated size for each record.
   */
  Cache(std::shared_ptr<Parquet> parquet,
        const Schema::Column& id_column,
        const Projection& projection,
        std::size_t max_size,
        std::size_t per_record_estimate);

  /// Destructor.
  ~Cache();

  /**
   * Return all projected columns for the given record.
   *
   * Arrays for the given record are removed from cache.
   *
   * This function might perform a query to fetch the requested record.
   */
  std::optional<value_t> fetch(recid_t);

  /**
   * Reset the cache.
   */
  void clear();

  /**
   * Reset which columns are returned by `find` and fetched from queries.
   *
   * If the cache already contains arrays, they may be purged and
   * re-fetched on the next call to `find`.
   */
  void projection(const Projection&);

private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace MzPeak::Util
