#pragma once

#include <bit>
#include <concepts>
#include <cstdint>
#include <cstring>

#include "hosq/detail/compiler.hh"

namespace hosq::detail::wire_integer {

// Fixed-width memcpy supports unaligned input; the byte reversal folds to a
// native instruction without relying on C++23 std::byteswap.
template <std::unsigned_integral UInt>
constexpr auto reverse(UInt value) noexcept -> UInt {
  UInt reversed = 0;
  for (unsigned i = 0; i < sizeof(UInt); ++i) {
    reversed = static_cast<UInt>((reversed << 8) | (value & 0xffu));
    value >>= 8;
  }
  return reversed;
}

template <std::unsigned_integral UInt>
HOSQ_ALWAYS_INLINE auto load(const unsigned char* p, bool little) noexcept
    -> UInt {
  UInt value;
  std::memcpy(&value, p, sizeof(value));
  return (std::endian::native == std::endian::little) == little ? value
                                                                : reverse(value);
}

// CBOR and MessagePack use big endian; BSON also needs little endian.
HOSQ_ALWAYS_INLINE auto load(const unsigned char* p, unsigned n,
                             bool little) noexcept -> std::uint64_t {
  if (n == 1) return *p;
  if constexpr (std::endian::native == std::endian::little ||
                std::endian::native == std::endian::big) {
    if (n == 2) return load<std::uint16_t>(p, little);
    if (n == 4) return load<std::uint32_t>(p, little);
    if (n == 8) return load<std::uint64_t>(p, little);
  }
  std::uint64_t result = 0;
  for (unsigned i = 0; i < n; ++i) {
    if (little)
      result |= std::uint64_t{p[i]} << (8 * i);
    else
      result = (result << 8) | p[i];
  }
  return result;
}

HOSQ_ALWAYS_INLINE auto load_be(const unsigned char* p, unsigned n) noexcept
    -> std::uint64_t {
  return load(p, n, false);
}

template <std::unsigned_integral UInt>
HOSQ_ALWAYS_INLINE void store_be(char* p, UInt value) noexcept {
  if constexpr (std::endian::native == std::endian::little)
    value = reverse(value);
  if constexpr (std::endian::native == std::endian::little ||
                std::endian::native == std::endian::big) {
    std::memcpy(p, &value, sizeof(value));
  } else {
    for (unsigned i = 0; i < sizeof(UInt); ++i) {
      p[sizeof(UInt) - 1 - i] = static_cast<char>(value & 0xffu);
      value >>= 8;
    }
  }
}

}  // namespace hosq::detail::wire_integer
