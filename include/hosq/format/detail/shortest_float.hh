#pragma once

#include <bit>
#include <cstdint>
#include <optional>
#include <type_traits>

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

// Encode a binary64 value as binary16 or binary32 only if no bits are lost.
// Integer operations preserve signed zero and avoid dependence on FP rounding
// and flush-to-zero modes. Leave NaNs in their original representation.
template <class UInt>
constexpr auto exact_float_bits(double value) noexcept -> std::optional<UInt> {
  static_assert(std::is_same_v<UInt, std::uint16_t> || std::is_same_v<UInt, std::uint32_t>);
  constexpr int fraction_bits = sizeof(UInt) == 2 ? 10 : 23;
  constexpr int bias = sizeof(UInt) == 2 ? 15 : 127;
  const auto bits = std::bit_cast<std::uint64_t>(value);
  const auto sign = static_cast<UInt>((bits >> 63) << (8 * sizeof(UInt) - 1));
  const auto exponent = static_cast<int>((bits >> 52) & 2047);
  const auto fraction = bits & ((1ULL << 52) - 1);
  if (exponent == 2047) {
    if (fraction) return std::nullopt;
    return static_cast<UInt>(sign | ((2 * bias + 1) << fraction_bits));
  }
  if (exponent == 0 && fraction == 0) return sign;

  const int target = exponent - 1023 + bias;
  if (target > 2 * bias || target < 1 - fraction_bits) return std::nullopt;
  // Subnormals shift the implicit leading one into the fraction.
  const int shift = 52 - fraction_bits + (target <= 0 ? 1 - target : 0);
  const auto significand = fraction | (1ULL << 52);
  if (significand & ((1ULL << shift) - 1)) return std::nullopt;
  const auto base = target > 0 ? (target - 1) << fraction_bits : 0;
  return static_cast<UInt>(sign | (base + (significand >> shift)));
}

}  // namespace hosq::detail
