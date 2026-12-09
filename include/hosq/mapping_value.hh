#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/fwd.hh"

namespace hosq {

/// Ordered mapping entries, independent of a reader or wire format.
///
/// Each key and value is stored in one pair, so insertion, removal, and
/// reordering cannot leave unequal key/value counts. Keys need not be hashable
/// or comparable. Duplicate keys are retained; typed mapping pipelines validate
/// them using semantic key equality. A fixed extent stores the entries inline.
template <class K, class V, std::size_t Extent>
class MappingValue {
 public:
  using key_type = K;
  using mapped_type = V;
  using entry_type = std::pair<K, V>;
  using storage_type =
      std::conditional_t<Extent == std::dynamic_extent, std::vector<entry_type>,
                         std::array<entry_type, Extent>>;
  using iterator = typename storage_type::iterator;
  using const_iterator = typename storage_type::const_iterator;

  auto entries() noexcept -> storage_type& { return entries_; }

  [[nodiscard]] auto entries() const noexcept -> const storage_type& {
    return entries_;
  }

  auto begin() noexcept -> iterator { return entries_.begin(); }

  [[nodiscard]] auto begin() const noexcept -> const_iterator {
    return entries_.begin();
  }

  auto end() noexcept -> iterator { return entries_.end(); }

  [[nodiscard]] auto end() const noexcept -> const_iterator {
    return entries_.end();
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    return entries_.size();
  }

  [[nodiscard]] auto empty() const noexcept -> bool { return entries_.empty(); }

  auto clear() noexcept -> void
    requires(Extent == std::dynamic_extent)
  {
    entries_.clear();
  }

  auto reserve(std::size_t count) -> void
    requires(Extent == std::dynamic_extent)
  {
    entries_.reserve(count);
  }

  template <class... Args>
  auto emplace_back(Args&&... args) -> entry_type&
    requires(Extent == std::dynamic_extent)
  {
    return entries_.emplace_back(std::forward<Args>(args)...);
  }

 private:
  storage_type entries_{};
};

namespace detail {

template <class T>
struct IsMappingValue : std::false_type {};

template <class K, class V, std::size_t Extent>
struct IsMappingValue<MappingValue<K, V, Extent>> : std::true_type {};

}  // namespace detail

}  // namespace hosq
