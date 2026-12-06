#pragma once

#include <cstddef>
#include <array>

namespace hosq::detail {

alignas(64) inline constexpr auto decimal_digit_pairs =
    []() -> std::array<char, 200> {
  std::array<char, 200> digits{};
  for (std::size_t i = 0; i < 100; ++i) {
    digits[i * 2] = static_cast<char>('0' + i / 10);
    digits[i * 2 + 1] = static_cast<char>('0' + i % 10);
  }
  return digits;
}();

}  // namespace hosq::detail
