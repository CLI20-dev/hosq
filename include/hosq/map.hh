#pragma once

#include <cstddef>

namespace hosq {

/// Separate storage for the key and value pipelines of object decode::each.
///
/// This is not a key-value container. `keys` and `values` are the storages
/// declared by the key pipeline and value pipeline respectively. They may be
/// scalar scratch values or aggregate storages such as vectors.
template <class Keys, class Values>
struct Map {
  using keys_type = Keys;
  using values_type = Values;

  auto keys() noexcept -> Keys& { return keys_; }

  [[nodiscard]] auto keys() const noexcept -> const Keys& { return keys_; }

  auto values() noexcept -> Values& { return values_; }

  [[nodiscard]] auto values() const noexcept -> const Values& { return values_; }

  auto clear() noexcept -> void {
    if constexpr (requires(Keys& k) { k.clear(); }) {
      keys_.clear();
    } else {
      keys_ = Keys{};
    }
    if constexpr (requires(Values& v) { v.clear(); }) {
      values_.clear();
    } else {
      values_ = Values{};
    }
  }

 private:
  Keys keys_{};
  Values values_{};
};

}  // namespace hosq
