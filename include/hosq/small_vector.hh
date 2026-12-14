#pragma once

#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

/// A growable sequence with N inline slots. Only the overflow is heap-backed.
/// Use indexing or iteration: the two parts are not a contiguous range.
template <class T, std::size_t N>
class SmallVector {
  // Avoid constructing unused class objects. Numeric slots need no flags.
  static constexpr bool plain = std::is_arithmetic_v<T>;
  using Slot = std::conditional_t<plain, T, std::optional<T>>;

  struct Extra {
    T value;
  };

  std::array<Slot, N> local_{};
  std::vector<Extra> extra_;
  std::size_t used_ = 0;

  template <class Self>
  struct Iterator {
    using value_type = T;
    using difference_type = std::ptrdiff_t;
    using iterator_concept = std::forward_iterator_tag;
    Self* owner{};
    std::size_t pos{};

    auto operator*() const -> decltype(auto) { return (*owner)[pos]; }

    auto operator++() -> Iterator& {
      ++pos;
      return *this;
    }

    auto operator++(int) -> Iterator {
      auto old = *this;
      ++*this;
      return old;
    }

    auto operator==(const Iterator&) const -> bool = default;
  };

 public:
  using value_type = T;
  using iterator = Iterator<SmallVector>;
  using const_iterator = Iterator<const SmallVector>;

  auto begin() noexcept -> iterator { return {this, 0}; }

  auto end() noexcept -> iterator { return {this, size()}; }

  [[nodiscard]] auto begin() const noexcept -> const_iterator {
    return {this, 0};
  }

  [[nodiscard]] auto end() const noexcept -> const_iterator {
    return {this, size()};
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    return used_ + extra_.size();
  }

  [[nodiscard]] auto capacity() const noexcept -> std::size_t {
    return N + extra_.capacity();
  }

  [[nodiscard]] auto empty() const noexcept -> bool { return size() == 0; }

  void reserve(std::size_t n) {
    if (n > N) extra_.reserve(n - N);
  }

  auto operator[](std::size_t i) -> T& {
    if (i >= N) return extra_[i - N].value;
    if constexpr (plain)
      return local_[i];
    else
      // Valid indices below N belong to the engaged prefix.
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
      return *local_[i];
  }

  auto operator[](std::size_t i) const -> const T& {
    if (i >= N) return extra_[i - N].value;
    if constexpr (plain)
      return local_[i];
    else
      // Valid indices below N belong to the engaged prefix.
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
      return *local_[i];
  }

  auto front() -> T& { return (*this)[0]; }

  [[nodiscard]] auto front() const -> const T& { return (*this)[0]; }

  auto back() -> T& { return (*this)[size() - 1]; }

  [[nodiscard]] auto back() const -> const T& { return (*this)[size() - 1]; }
  template <class... Args>
  auto emplace_back(Args&&... args) -> T&;

  void push_back(const T& v) { emplace_back(v); }

  void push_back(T&& v) { emplace_back(std::move(v)); }

  void pop_back() {
    if (!extra_.empty()) {
      extra_.pop_back();
      return;
    }
    --used_;
    if constexpr (!plain) local_[used_].reset();
  }

  void clear() {
    extra_.clear();
    if constexpr (plain)
      used_ = 0;
    else
      while (used_) pop_back();
  }

  friend auto operator==(const SmallVector& a, const SmallVector& b) -> bool {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
      if (!(a[i] == b[i])) return false;
    return true;
  }
};

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {

template <class T, std::size_t N>
template <class... Args>
auto SmallVector<T, N>::emplace_back(Args&&... args) -> T& {
  if (used_ == N)
    return extra_.emplace_back(Extra{T(std::forward<Args>(args)...)}).value;
  if constexpr (plain)
    local_[used_] = T(std::forward<Args>(args)...);
  else
    local_[used_].emplace(std::forward<Args>(args)...);
  return (*this)[used_++];
}

}  // namespace hosq
