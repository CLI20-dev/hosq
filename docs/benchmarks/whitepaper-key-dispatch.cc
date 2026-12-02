// Reproduce the three-key example and check it against HOSQ and linear lookup.
// From the repository root, inspect the assembly of key_index and hosq_index:
//   clang++ -std=c++20 -O3 -Iinclude -S docs/benchmarks/whitepaper-key-dispatch.cc
// Build without -S and run the executable to check all 256^3 three-byte inputs.

#include <array>
#include <cstdlib>
#include <string_view>
#include <tuple>

#include "hosq/meta_match.hh"

int key_index(std::string_view s) {
  if (s.size() != 3) return -1;
  switch (s[1]) {
    case 'a': return s == "cat" ? 0 : -1;
    case 'u':
      switch (s[2]) {
        case 't': return s == "cut" ? 1 : -1;
        case 'p': return s == "cup" ? 2 : -1;
      }
      break;
  }
  return -1;
}

int hosq_index(std::string_view input) {
  using hosq::meta::make_handler;
  int index = -1;
  auto handlers = std::tuple{
      make_handler<"cat">([&] { index = 0; }),
      make_handler<"cut">([&] { index = 1; }),
      make_handler<"cup">([&] { index = 2; })};
  hosq::meta::match(input, handlers);
  return index;
}

void check(std::string_view input) {
  constexpr std::array<std::string_view, 3> keys{"cat", "cut", "cup"};
  int expected = -1;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (input == keys[i]) expected = static_cast<int>(i);
  }
  if (key_index(input) != expected || hosq_index(input) != expected) {
    std::abort();
  }
}

int main() {
  for (auto input : {"", "c", "cu", "cats", "cute", "cups"}) check(input);
  for (unsigned first = 0; first < 256; ++first) {
    for (unsigned middle = 0; middle < 256; ++middle) {
      for (unsigned last = 0; last < 256; ++last) {
        const char bytes[]{static_cast<char>(first), static_cast<char>(middle),
                           static_cast<char>(last)};
        check({bytes, sizeof(bytes)});
      }
    }
  }
}
