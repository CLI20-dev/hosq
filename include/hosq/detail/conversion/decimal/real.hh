#pragma once

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>

#include "hosq/detail/compiler.hh"
#include "hosq/detail/conversion/decimal/digits.hh"

namespace hosq::detail::real_format {

// Adapted from f64_bin_to_dec and write_u64_len_16_to_17_trim in yyjson
// 0.12.0 (commit 8b4a38dc994a).
// Copyright (c) 2020 YaoYuan <ibireme@gmail.com>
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

inline auto write_4_digits(char* out, std::uint32_t group) noexcept -> char* {
  const auto hi = (group * 5243u) >> 19;
  const auto lo = group - hi * 100u;
  std::memcpy(
      out, ::hosq::detail::decimal_digit_pairs.data() + hi * std::size_t{2}, 2);
  std::memcpy(out + 2,
              ::hosq::detail::decimal_digit_pairs.data() + lo * std::size_t{2},
              2);
  return out + 4;
}

// The candidate has 16 or 17 digits. Emit four at a time and skip
// low groups of zeros. Only the last emitted group needs trimming.
HOSQ_ALWAYS_INLINE auto write_significand(char* out, std::uint64_t value)
    -> char* {
  auto four = [&](std::uint32_t group) -> auto {
    out = write_4_digits(out, group);
  };
  const auto high = static_cast<std::uint32_t>(value / 100000000);
  const auto low = static_cast<std::uint32_t>(value % 100000000);
  const auto leading = high / 100000000;
  if (leading) *out++ = static_cast<char>('0' + leading);
  const auto head = high / 10000 % 10000;
  const auto middle = high % 10000;
  four(head);
  if (middle || low) four(middle);
  if (low) {
    four(low / 10000);
    if (low % 10000) four(low % 10000);
  }
  // The first digit is nonzero even when all subsequent digits are zero.
  while (out[-1] == '0') --out;
  return out;
}

// Write a non-negative fixed-point magnitude below 10000. Keep one
// digit after the decimal point even for a whole-valued real.
HOSQ_ALWAYS_INLINE auto write_decimal_parts(char* first, unsigned whole,
                                            unsigned part) -> char* {
  const auto* pairs = ::hosq::detail::decimal_digit_pairs.data();
  if (whole >= 100) {
    const auto top = whole / 100;
    const auto skip = static_cast<unsigned>(top < 10);
    std::memcpy(first, pairs + top * std::size_t{2} + skip, 2);
    first += 2 - skip;
  }
  const auto skip = static_cast<unsigned>(whole < 10);
  std::memcpy(first, pairs + (whole % 100) * std::size_t{2} + skip, 2);
  first += 2 - skip;
  *first++ = '.';
  std::memcpy(first, pairs + (part / 10000) * std::size_t{2}, 2);
  auto* end = write_4_digits(first + 2, part % 10000);
  while (end > first + 1 && end[-1] == '0') --end;
  return end;
}

HOSQ_ALWAYS_INLINE auto write_millionths(char* first, std::uint64_t rounded)
    -> char* {
  const auto whole = static_cast<unsigned>(rounded / 1000000);
  const auto part = static_cast<unsigned>(rounded % 1000000);
  return write_decimal_parts(first, whole, part);
}

// Called for non-integral binary64 values. In this range fixed notation is
// shortest (or tied for shortest). The necessary normalized powers of ten
// have an exact 64-bit significand, so one wide multiply suffices.
template <class Float>
HOSQ_ALWAYS_INLINE auto try_write_fraction(char* first, char* last, Float value)
    -> char* {
#if defined(__SIZEOF_INT128__)
  if constexpr (sizeof(Float) == 8 && std::numeric_limits<Float>::is_iec559 &&
                std::numeric_limits<Float>::digits == 53) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    constexpr auto hidden_bit = std::uint64_t{1} << 52;
    const auto magnitude = bits & ~(std::uint64_t{1} << 63);
    if (magnitude < std::bit_cast<std::uint64_t>(Float{0.001}) ||
        magnitude >= std::bit_cast<std::uint64_t>(Float{0x1p52}) ||
        last - first < 24)
      return nullptr;

    const auto fraction = bits & (hidden_bit - 1);
    if (fraction == 0) return nullptr;  // Asymmetric interval at a power of two.
    const int exponent = static_cast<int>(magnitude >> 52) - 1023 - 52;
    // Test the nearest millionth in integer arithmetic. In this range
    // adjacent grid points are more than one ULP apart. A successful
    // candidate is therefore shortest once trailing zeros are removed.
    // 10^6 = 2^6 * 15625, so half an ULP scales to 15625/2 units.
    if (magnitude < std::bit_cast<std::uint64_t>(Float{10000})) {
      const auto shift6 = static_cast<unsigned>(-exponent - 6);
      const auto scaled =
          static_cast<__uint128_t>(hidden_bit | fraction) * 15625;
      const auto rounded = static_cast<std::uint64_t>(
          (scaled + (std::uint64_t{1} << (shift6 - 1))) >> shift6);
      const auto residual =
          static_cast<std::uint64_t>(scaled) - (rounded << shift6);
      if (residual + 7812 <= 15624) {
        if (bits >> 63) *first++ = '-';
        return write_millionths(first, rounded);
      }
    }
    const int k = (exponent * 315653) >> 20;  // floor(log10(2^exponent))
    const int shift = exponent + ((-k * 217707) >> 16);
    static constexpr auto powers = []() -> auto {
      std::array<std::uint64_t, 20> table{};
      std::uint64_t five = 1;
      for (auto& scale : table) {
        scale = five << std::countl_zero(five);
        five *= 5;
      }
      return table;
    }();
    const auto scale = powers[-k];
    const auto binary = (hidden_bit | fraction) << (shift + 1);
    const auto product = static_cast<__uint128_t>(binary) * scale;
    const auto high = static_cast<std::uint64_t>(product >> 64);
    const auto low = static_cast<std::uint64_t>(product);

    // Test neighboring decimal candidates against half a binary ULP. Leave
    // the boundary cases to to_chars for its exact nearest-even decision.
    const auto digit = high % 10;
    const auto distance = (digit << 60) | (low >> 4);
    const auto half_ulp = scale >> (4 - shift);
    constexpr auto next_ten = std::uint64_t{10} << 60;
    const auto upper = distance + half_ulp;
    constexpr auto half = std::uint64_t{1} << 63;
    if (low == half || distance == half_ulp || next_ten - upper <= 1)
      return nullptr;
    const bool down = distance < half_ulp;
    const bool up = upper >= next_ten;
    const auto decimal =
        high - digit + ((down || up) ? (up ? 10 : 0) : digit + (low >= half));

    // Removing trailing zeros does not move the decimal point.
    const int point = 16 + (decimal >= 10000000000000000ULL) + k;
    if (bits >> 63) *first++ = '-';
    if (point <= 0) {
      *first++ = '0';
      *first++ = '.';
      std::memset(first, '0', static_cast<std::size_t>(-point));
      return write_significand(first - point, decimal);
    }
    auto* end = write_significand(first + 1, decimal);
    // Keep short integer prefixes in registers when inserting the point.
    switch (point) {
      case 1:
        *first = first[1];
        break;
      case 2:
        std::memmove(first, first + 1, 2);
        break;
      case 3:
        std::memmove(first, first + 1, 3);
        break;
      case 4:
        std::memmove(first, first + 1, 4);
        break;
      default:
        std::memmove(first, first + 1, static_cast<std::size_t>(point));
    }
    first[point] = '.';
    return end;
  }
#else
  (void)first;
  (void)last;
  (void)value;
#endif
  return nullptr;
}

// The caller reserves two extra characters after last for the real suffix.
inline auto format_real(char* first, char* last, double value)
    -> std::to_chars_result {
  const bool whole = std::trunc(value) == value;
  if (whole && std::abs(value) < 0x1p53) {
    const auto magnitude = static_cast<std::uint64_t>(std::abs(value));
    // Up to four digits, or with no trailing zero, fixed decimal is always
    // shorter than scientific notation. Preserve to_chars' choice elsewhere.
    if (magnitude < 10000 || magnitude % 10 != 0) {
      if (std::signbit(value)) *first++ = '-';
      auto result = std::to_chars(first, last, magnitude);
      if (result.ec == std::errc{}) {
        *result.ptr++ = '.';
        *result.ptr++ = '0';
      }
      return result;
    }
  }
  if (!whole) {
    if (char* end = try_write_fraction(first, last, value))
      return {.ptr = end, .ec = {}};
  }
  auto result = std::to_chars(first, last, value);
  if (result.ec == std::errc{} && whole) {
    const std::string_view text(first, result.ptr - first);
    if (text.find_first_of(".eE") == text.npos) {
      *result.ptr++ = '.';
      *result.ptr++ = '0';
    }
  }
  return result;
}

}  // namespace hosq::detail::real_format

namespace hosq::detail {

using real_format::format_real;

}  // namespace hosq::detail
