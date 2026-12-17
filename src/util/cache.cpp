/*

This file is part of the mzpeak project.  It is subject to the license
specified in the LICENSE file which can be found in the top-level
directory of this repository.

*/

#include <algorithm>
#include <memory>

#include "mzpeak/util/batch.h"
#include "mzpeak/util/cache.h"
#include "mzpeak/util/parquet.h"
#include "mzpeak/util/slice.h"

namespace MzPeak::Util {

/******************************************************************************/
static constexpr std::size_t min_cache_size = 10 * 1024 * 1024;
static constexpr std::size_t min_per_rec_size = 1024 * 1024;

/******************************************************************************/
class Cache::Impl final {
public:
  /// Cache type.
  using cache_t = std::map<recid_t, value_t>;

  /// Due to Arrow. :(
  using length_t = int64_t;

  /// Location of a group of elements that have the same record ID.
  struct Loc {
    recid_t rec_id;
    length_t offset;
    length_t length;
  };

  /// Constructor.
  Impl(std::shared_ptr<Parquet> parquet,
       const Schema::Column& id_column,
       const Projection& projection,
       std::size_t max_size,
       std::size_t per_record_estimate)
      : parquet_(std::move(parquet))
      , id_column_(id_column)
      , projection_(projection)
      , max_size_(max_size)
      , per_record_estimate_(per_record_estimate)
      , size_{}
  {
    max_size_ = std::max(max_size_, min_cache_size);
    per_record_estimate_ = std::max(per_record_estimate_, min_per_rec_size);
  }

  /// Fetch a record, possibly making a query.
  std::optional<value_t> fetch(recid_t);

  /// Get a specific record.
  std::optional<value_t> get(recid_t);

  /// Load more data.
  std::optional<value_t> load(recid_t);

  /// Insert arrays from the given batch.
  void insert(const Batch&);

  /// Compute a list of record offsets.
  template <Type T> std::vector<Loc> scan(const std::shared_ptr<arrow::Array>&);

  /// Change the default projection.
  void projection(const Projection& p);

  /// Clear the cache.
  void clear()
  {
    cache_.clear();
    size_ = 0;
  }

private:
  std::shared_ptr<Parquet> parquet_;
  Schema::Column id_column_;
  Projection projection_;
  std::size_t max_size_;
  std::size_t per_record_estimate_;
  std::size_t size_;
  cache_t cache_;
};

/******************************************************************************/
std::optional<Cache::value_t> Cache::Impl::fetch(recid_t id)
{
  auto rec = get(id);

  if (rec.has_value()) {
    return rec;
  } else {
    return load(id);
  }
}

/******************************************************************************/
std::optional<Cache::value_t> Cache::Impl::get(recid_t id)
{
  auto loc = cache_.find(id);
  if (loc == cache_.end()) return {};

  auto res = std::move(loc->second);
  size_ -= res->size();
  cache_.erase(loc);
  return res;
}

/******************************************************************************/
std::optional<Cache::value_t> Cache::Impl::load(recid_t id)
{
  /// FIXME: This code assumes the access pattern is asking for
  /// records in increasing order of ID.  We may want to allow
  /// decreasing too.

  recid_t min_id = id;
  recid_t max_id = id;

  if (cache_.empty() || size_ == 0 || size_ >= max_size_) {
    clear();
    max_id = min_id + (max_size_ / per_record_estimate_);
  } else {
    per_record_estimate_ = std::max(size_ / cache_.size(), min_per_rec_size);
    std::size_t avail_bytes = max_size_ - size_;

    if (avail_bytes >= per_record_estimate_) {
      std::size_t avail_recs = avail_bytes / per_record_estimate_;
      if (avail_recs > 1) max_id = id + avail_recs;
    }
  }

  Projection projection(projection_);
  projection.project(id_column_);

  Query query = Query::Builder(id_column_)
                    .ge(min_id)
                    .and_(Query::Builder(id_column_).le(max_id));

  auto plan = parquet_->plan(query);
  auto executor = parquet_->executor(projection);

  for (const auto& batch : executor.read(query, plan)) {
    insert(batch);
  }

  return get(id);
}

/******************************************************************************/
void Cache::Impl::insert(const Batch& batch)
{
  std::optional<Type> t = id_column_.second->type();
  std::shared_ptr<arrow::Array> id_ary = batch.raw(id_column_);

  if (!t.has_value() || id_ary == nullptr) {
    throw TypeError("ID column must have a type assigned and be projected");
  }

  auto locs = lift_type(t.value(), [&]<Type T> { return scan<T>(id_ary); });

  for (const auto& loc : locs) {
    std::shared_ptr<Slice> slice = nullptr;

    if (auto existing = cache_.find(loc.rec_id); existing != cache_.end()) {
      // N.B. We may have read part of a record from another batch.
      size_ -= existing->second->size();
      slice = existing->second;
    } else {
      slice = std::shared_ptr<Slice>(new Slice(projection_.get()));
    }

    for (const auto& column : projection_.get()) {
      auto ary = batch.raw(column)->Slice(loc.offset, loc.length);
      slice->append(column, ary);
    }

    size_ += slice->size();
    cache_[loc.rec_id] = slice;
  }
}

/******************************************************************************/
template <Type T>
std::vector<Cache::Impl::Loc>
Cache::Impl::scan(const std::shared_ptr<arrow::Array>& ary)
{
  using I = type_traits<T>::value_type;

  if constexpr (std::integral<I>) {
    using array_type = type_traits<T>::array_type;
    using array_ptr_type = std::shared_ptr<array_type>;

    array_ptr_type casted = std::static_pointer_cast<array_type>(ary);
    std::vector<Loc> res;
    std::optional<Loc> last{};

    for (int64_t index : std::views::iota(0, casted->length())) {
      if (casted->IsValid(index)) {
        recid_t id = static_cast<recid_t>(casted->Value(index));

        if (last.has_value() && last.value().rec_id != id) {
          res.push_back(last.value());
          last = Loc{.rec_id = id, .offset = index, .length = 1};
        } else {
          if (!last.has_value()) {
            last = Loc{.rec_id = id, .offset = index, .length = 1};
          } else {
            last.value().length += 1;
          }
        }
      }
    }

    if (last.has_value()) res.push_back(last.value());
    return res;
  } else {
    throw TypeError("ID column must be an integer");
  }
}

/******************************************************************************/
void Cache::Impl::projection(const Projection& p)
{
  projection_ = p;
  clear();
}

/******************************************************************************/
/*
 * Cache members.
 */
/******************************************************************************/

/******************************************************************************/
Cache::Cache(std::shared_ptr<Parquet> parquet,
             const Schema::Column& id_column,
             const Projection& projection,
             std::size_t max_size,
             std::size_t per_record_estimate)
    : impl_(std::make_unique<Impl>(
          std::move(parquet), id_column, projection, max_size, per_record_estimate))
{
}

/******************************************************************************/
Cache::~Cache() = default;

/******************************************************************************/
std::optional<Cache::value_t> Cache::fetch(recid_t id) { return impl_->fetch(id); }

/******************************************************************************/
void Cache::clear() { impl_->clear(); }

/******************************************************************************/
void Cache::projection(const Projection& p) { impl_->projection(p); }

/******************************************************************************/

} // namespace MzPeak::Util
