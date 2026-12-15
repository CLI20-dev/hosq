#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>

#include "hosq/detail/conversion/utf8.hh"

namespace hosq::detail {

// For short strings made entirely of three-byte sequences, accumulate
// errors without branching per byte. E0 and ED require tighter bounds
// on their second byte, so leave both to the full validator.
inline auto valid_map_text(std::string_view s) -> bool {
  if (s.size() >= 6 && s.size() <= 24 && s.size() % 3 == 0) {
    const auto* p = ::hosq::detail::byte_data(s.data());
    unsigned bad = 0;
    for (std::size_t i = 0; i < s.size(); i += 3) {
      const unsigned a = p[i];
      bad |= (a - 0xe1u > 0xeu || a == 0xedu);
      bad |= ((p[i + 1] ^ 128u) | (p[i + 2] ^ 128u)) >> 6;
    }
    if (!bad) return true;
  }
  return valid_binary_owned_utf8(s);
}

// The first and last words may overlap. Together with the middle word
// they cover exactly the key. Reuse the validated bytes for the copy.
inline auto copy_ascii_key(char* out, std::string_view key) -> bool {
  const auto n = key.size();
  if (n < 8 || n > 24) return false;
  std::uint64_t a = 0, b = 0, c = 0;
  std::memcpy(&a, key.data(), 8);
  std::memcpy(&b, key.data() + n - 8, 8);
  if (n > 16) std::memcpy(&c, key.data() + 8, 8);
  if ((a | b | c) & 0x8080808080808080ULL) return false;
  std::memcpy(out, &a, 8);
  if (n > 16) std::memcpy(out + 8, &c, 8);
  std::memcpy(out + n - 8, &b, 8);
  return true;
}

}  // namespace hosq::detail
