#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace hosq::bson::array_index {

struct Entry {
  std::array<char, 4> text{};
  std::uint8_t len;
};

inline constexpr auto kTable = []() -> auto {
  std::array<Entry, 1000> table{};
  for (std::size_t i = 0; i < 1000; ++i) {
    if (i < 10) {
      table[i].text[0] = static_cast<char>('0' + i);
      table[i].text[1] = '\0';
      table[i].len = 1;
    } else if (i < 100) {
      table[i].text[0] = static_cast<char>('0' + (i / 10));
      table[i].text[1] = static_cast<char>('0' + (i % 10));
      table[i].text[2] = '\0';
      table[i].len = 2;
    } else {
      table[i].text[0] = static_cast<char>('0' + (i / 100));
      table[i].text[1] = static_cast<char>('0' + ((i / 10) % 10));
      table[i].text[2] = static_cast<char>('0' + (i % 10));
      table[i].text[3] = '\0';
      table[i].len = 3;
    }
  }
  return table;
}();

}  // namespace hosq::bson::array_index
