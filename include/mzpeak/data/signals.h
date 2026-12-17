/*

This file is part of the mzpeak.h project.  It is subject to the
license specified in the LICENSE file which can be found in the
top-level directory of this repository.

*/

#pragma once

#include <arrow/array.h>
#include <set>

#include "mzpeak/data/array_index.h"
#include "mzpeak/util/manager.h"
#include "mzpeak/util/parquet.h"

namespace MzPeak::Data {

/**
 * Low-level access to a single data table in a Parquet file.
 */
class Signals {
public:
  /// Constructor.
  Signals(std::shared_ptr<Util::Manager>, std::shared_ptr<Util::Parquet>);

  /// Destructor.
  ~Signals();

  /**
   * Access the ArrayIndex for this data file.
   */
  const std::shared_ptr<ArrayIndex>& array_index() const;

  /**
   * Get the number of records in this data file.
   */
  std::size_t record_count() const;

  /**
   * Access the list of projected dimensions.
   */
  const std::vector<Data::ArrayIndex::Dimension>& dimensions() const;

  /**
   * Set which dimensions are returned from queries.
   */
  void dimensions(const std::vector<Data::ArrayIndex::Dimension>&);

  /**
   * Set which dimensions are returned from queries.
   */
  void dimensions(const std::set<Schema::PSI::ArrayType>&);

  /**
   * Low-level interface for accessing a column given its name.
   *
   * Useful if you need to manually construct queries.
   */
  std::optional<Schema::Column> column(std::string_view) const;

  /**
   * Low-level interface for accessing a column given an array index entry.
   */
  std::optional<Schema::Column> column(const ArrayIndex::Entry&) const;

  /**
   * Low-level interface for accessing a column given a dimension and
   * a buffer format.
   *
   * Returns the first matching column.
   */
  std::optional<Schema::Column> column(const ArrayIndex::Dimension&,
                                       Schema::BufferFormat) const;

  /**
   * Return data for a record give its ID.
   */
  std::optional<std::shared_ptr<Util::Slice>> fetch(int64_t);

private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace MzPeak::Data
