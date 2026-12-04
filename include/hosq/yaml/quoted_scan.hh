#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace hosq::yaml::quoted_detail {

// Quoted bodies use four ASCII sentinels on input; on output, bytes requiring
// an escape are C0, DEL, quote and backslash. Non-ASCII bytes are already
// validated before either operation. Return a count, never reading padding.
template <bool Reading>
auto ordinary_prefix(std::string_view text) noexcept -> std::size_t {
  constexpr std::uint64_t kHigh = 0x8080808080808080ULL;
  constexpr std::uint64_t kLow = 0x7f7f7f7f7f7f7f7fULL;
  constexpr std::uint64_t kOnes = 0x0101010101010101ULL;
  // Each lane stays in [0, 254] after addition, so flags are exact even when
  // a matching lane sits immediately before a non-matching one.
  constexpr auto matching = [&](std::uint64_t word, unsigned char c) {
    const auto x = word ^ (c * kOnes);
    return ~(((x & kLow) + kLow) | x) & kHigh;
  };
  std::size_t i = 0;
  for (; text.size() - i >= 8; i += 8) {
    std::uint64_t word;
    std::memcpy(&word, text.data() + i, 8);
    auto flags = matching(word, '"') | matching(word, '\\');
    if constexpr (Reading) {
      flags |= matching(word, '\n') | matching(word, '\r');
    } else {
      flags |= matching(word, 0x7f) |
               (~(((word & kLow) + (0x60 * kOnes)) | word) & kHigh);
    }
    if (flags != 0) {
      if constexpr (std::endian::native == std::endian::little)
        return i + static_cast<std::size_t>(std::countr_zero(flags) / 8);
      else if constexpr (std::endian::native == std::endian::big)
        return i + static_cast<std::size_t>(std::countl_zero(flags) / 8);
      else
        break;
    }
  }
  for (; i < text.size(); ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (c == '"' || c == '\\') break;
    if constexpr (Reading) {
      if (c == '\n' || c == '\r') break;
    } else {
      if (c < 0x20 || c == 0x7f) break;
    }
  }
  return i;
}

}  // namespace hosq::yaml::quoted_detail
