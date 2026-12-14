#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include "hosq/detail/compiler.hh"
#include "hosq/detail/conversion/decimal/digits.hh"

// Decimal block decomposition adapted from Glaze v9.1.0,
// include/glaze/util/itoa.hpp. All pairs share hosq's single 200-byte ASCII
// table.

// MIT License
//
// Copyright (c) 2019 - present, Stephen Berry
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

namespace hosq::detail::decimal_integer {

// 128-bit multiplication for efficient division by 100000000
// Modern compilers optimize regular division the same way, but this ensures it
#if defined(__SIZEOF_INT128__)
HOSQ_ALWAYS_INLINE auto div_1e8(std::uint64_t value) noexcept -> std::uint64_t {
  constexpr __uint128_t multiplier = 0xabcc77118461cefdULL;
  constexpr std::uint64_t shift = 90;
  return static_cast<std::uint64_t>(
      (static_cast<__uint128_t>(value) * multiplier) >> shift);
}
#else
HOSQ_ALWAYS_INLINE auto div_1e8(std::uint64_t value) noexcept -> std::uint64_t {
  return value / 100000000ULL;
}
#endif

// ==================== std::uint32_t implementations ====================
// Note: We use `buf + N - lz` offsets instead of `buf -= lz` followed by `buf +
// N`. Forming a pointer before the start of an array is undefined behavior in
// C++, even if the pointer is never dereferenced. `buf -= lz` when buf points to
// the start of an allocation and lz=1 violates this. GCC _FORTIFY_SOURCE with
// LTO correctly detects and aborts on this. The compiler optimizes `buf + N -
// lz` identically (single sub, then offsets).

HOSQ_ALWAYS_INLINE auto u32_2(char* buf, std::uint32_t val) noexcept -> char* {
  if (val < 10) {
    *buf = static_cast<char>('0' + val);
    return buf + 1;
  }
  std::memcpy(buf, decimal_digit_pairs.data() + val * std::size_t{2}, 2);
  return buf + 2;
}

HOSQ_ALWAYS_INLINE auto u32_4(char* buf, std::uint32_t val) noexcept -> char* {
  const std::uint32_t aa = (val * 5243) >> 19;  // val / 100
  const std::uint32_t lz = aa < 10;
  std::memcpy(buf, decimal_digit_pairs.data() + ((aa * 2) | lz), 2);
  std::memcpy(buf + 2 - lz,
              decimal_digit_pairs.data() + std::size_t{2} * (val - aa * 100), 2);
  return buf + 4 - lz;
}

HOSQ_ALWAYS_INLINE auto u32_6(char* buf, std::uint32_t val) noexcept -> char* {
  const auto aa = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(val) * 429497) >> 32);  // val / 10000
  const std::uint32_t bbcc = val - aa * 10000;
  const std::uint32_t bb = (bbcc * 5243) >> 19;  // bbcc / 100
  const std::uint32_t lz = aa < 10;
  std::memcpy(buf, decimal_digit_pairs.data() + ((aa * 2) | lz), 2);
  std::memcpy(buf + 2 - lz, decimal_digit_pairs.data() + std::size_t{2} * (bb),
              2);
  std::memcpy(buf + 4 - lz,
              decimal_digit_pairs.data() + std::size_t{2} * (bbcc - bb * 100),
              2);
  return buf + 6 - lz;
}

HOSQ_ALWAYS_INLINE auto u32_8(char* buf, std::uint32_t val) noexcept -> char* {
  const auto aabb = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(val) * 109951163) >> 40);  // val / 10000
  const std::uint32_t ccdd = val - aabb * 10000;
  const std::uint32_t aa = (aabb * 5243) >> 19;  // aabb / 100
  const std::uint32_t cc = (ccdd * 5243) >> 19;  // ccdd / 100
  const std::uint32_t lz = aa < 10;
  std::memcpy(buf, decimal_digit_pairs.data() + ((aa * 2) | lz), 2);
  std::memcpy(buf + 2 - lz,
              decimal_digit_pairs.data() + std::size_t{2} * (aabb - aa * 100),
              2);
  std::memcpy(buf + 4 - lz, decimal_digit_pairs.data() + std::size_t{2} * (cc),
              2);
  std::memcpy(buf + 6 - lz,
              decimal_digit_pairs.data() + std::size_t{2} * (ccdd - cc * 100),
              2);
  return buf + 8 - lz;
}

HOSQ_ALWAYS_INLINE auto u32_10(char* buf, std::uint32_t val) noexcept -> char* {
  const auto aabbcc = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(val) * 3518437209ul) >> 45);  // val / 10000
  const auto aa = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(aabbcc) * 429497) >> 32);  // aabbcc / 10000
  const std::uint32_t ddee = val - aabbcc * 10000;
  const std::uint32_t bbcc = aabbcc - aa * 10000;
  const std::uint32_t bb = (bbcc * 5243) >> 19;
  const std::uint32_t dd = (ddee * 5243) >> 19;
  const std::uint32_t lz = aa < 10;
  std::memcpy(buf, decimal_digit_pairs.data() + ((aa * 2) | lz), 2);
  std::memcpy(buf + 2 - lz, decimal_digit_pairs.data() + std::size_t{2} * (bb),
              2);
  std::memcpy(buf + 4 - lz,
              decimal_digit_pairs.data() + std::size_t{2} * (bbcc - bb * 100),
              2);
  std::memcpy(buf + 6 - lz, decimal_digit_pairs.data() + std::size_t{2} * (dd),
              2);
  std::memcpy(buf + 8 - lz,
              decimal_digit_pairs.data() + std::size_t{2} * (ddee - dd * 100),
              2);
  return buf + 10 - lz;
}

// Fixed 8-digit output (no leading zero handling)
HOSQ_ALWAYS_INLINE auto u64_len_8(char* buf, std::uint32_t val) noexcept
    -> char* {
  const auto aabb = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(val) * 109951163) >> 40);
  const std::uint32_t ccdd = val - aabb * 10000;
  const std::uint32_t aa = (aabb * 5243) >> 19;
  const std::uint32_t cc = (ccdd * 5243) >> 19;
  std::memcpy(buf, decimal_digit_pairs.data() + std::size_t{2} * (aa), 2);
  std::memcpy(buf + 2,
              decimal_digit_pairs.data() + std::size_t{2} * (aabb - aa * 100),
              2);
  std::memcpy(buf + 4, decimal_digit_pairs.data() + std::size_t{2} * (cc), 2);
  std::memcpy(buf + 6,
              decimal_digit_pairs.data() + std::size_t{2} * (ccdd - cc * 100),
              2);
  return buf + 8;
}

// Fixed 4-digit output (no leading zero handling)
HOSQ_ALWAYS_INLINE auto u64_len_4(char* buf, std::uint32_t val) noexcept
    -> char* {
  const std::uint32_t aa = (val * 5243) >> 19;
  std::memcpy(buf, decimal_digit_pairs.data() + std::size_t{2} * (aa), 2);
  std::memcpy(buf + 2,
              decimal_digit_pairs.data() + std::size_t{2} * (val - aa * 100), 2);
  return buf + 4;
}

// 1-8 digits with leading zero handling
HOSQ_ALWAYS_INLINE auto u64_len_1_8(char* buf, std::uint32_t val) noexcept
    -> char* {
  if (val < 100) {
    return u32_2(buf, val);
  } else if (val < 10000) {
    return u32_4(buf, val);
  } else if (val < 1000000) {
    return u32_6(buf, val);
  } else {
    return u32_8(buf, val);
  }
}

// 5-8 digits with leading zero handling
HOSQ_ALWAYS_INLINE auto u64_len_5_8(char* buf, std::uint32_t val) noexcept
    -> char* {
  if (val < 1000000) {
    return u32_6(buf, val);
  } else {
    return u32_8(buf, val);
  }
}

inline auto write_magnitude(char* buf, std::uint32_t val) noexcept -> char* {
  if (val < 100) {
    return u32_2(buf, val);
  } else if (val < 10000) {
    return u32_4(buf, val);
  } else if (val < 1000000) {
    return u32_6(buf, val);
  } else if (val < 100000000) {
    return u32_8(buf, val);
  } else {
    return u32_10(buf, val);
  }
}

inline auto write_magnitude(char* buf, std::uint64_t val) noexcept -> char* {
  if (val < 100000000) {
    return u64_len_1_8(buf, static_cast<std::uint32_t>(val));
  } else if (val < 10000000000000000ull) {
    const std::uint64_t hgh = div_1e8(val);
    const auto low = static_cast<std::uint32_t>(val - hgh * 100000000);
    buf = u64_len_1_8(buf, static_cast<std::uint32_t>(hgh));
    return u64_len_8(buf, low);
  } else {
    const std::uint64_t tmp = div_1e8(val);
    const auto low = static_cast<std::uint32_t>(val - tmp * 100000000);
    const auto hgh = static_cast<std::uint32_t>(tmp / 10000);
    const auto mid = static_cast<std::uint32_t>(
        tmp - static_cast<std::uint64_t>(hgh) * 10000);
    buf = u64_len_5_8(buf, hgh);
    buf = u64_len_4(buf, mid);
    return u64_len_8(buf, low);
  }
}

// The caller must provide at least the maximum printed width for T.
template <std::integral T>
  requires(!std::same_as<T, bool> && sizeof(T) <= 8)
inline auto write(char* out, T value) noexcept -> char* {
  using U = std::make_unsigned_t<T>;
  const bool negative = std::signed_integral<T> && value < 0;
  const auto raw = static_cast<U>(value);
  const auto magnitude = negative ? static_cast<U>(U{0} - raw) : raw;
  if constexpr (std::signed_integral<T>) {
    *out = '-';
    out += negative;
  }
  if constexpr (sizeof(T) <= 4)
    return write_magnitude(out, static_cast<std::uint32_t>(magnitude));
  else
    return write_magnitude(out, static_cast<std::uint64_t>(magnitude));
}

}  // namespace hosq::detail::decimal_integer
