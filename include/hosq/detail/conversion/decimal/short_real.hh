#pragma once

#include <charconv>
#include <cmath>

namespace hosq::detail {

// In this range fixed notation is no longer than scientific notation.
// A multiple of 2^-10 needs at most ten fractional digits. Any shorter
// unequal decimal differs by at least 1e-10, well over one binary64 ULP.
// Keep the decimal point even for integral reals, including negative zero.
inline auto write_short_real(char* out, double value) -> char* {
  if (std::abs(value) < 10000 && (value == 0 || std::abs(value) >= 0.0625)) {
    auto mag = std::abs(value) * 1024;
    auto u = static_cast<unsigned>(mag);
    if (mag == static_cast<double>(u)) {
      if (std::signbit(value)) *out++ = '-';
      auto* p = std::to_chars(out, out + 4, u >> 10).ptr;
      *p++ = '.';
      u &= 1023;
      for (;;) {
        u *= 10;
        *p++ = static_cast<char>('0' + (u >> 10));
        u &= 1023;
        if (u == 0) break;
      }
      return p;
    }
  }
  return nullptr;
}

}  // namespace hosq::detail
