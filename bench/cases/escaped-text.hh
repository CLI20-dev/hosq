#pragma once

#include <random>
#include <string_view>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto escaped_text() -> PlainDoc {
  auto out = mixed_types();
  // Mix isolated escapes and bursts at varying offsets. Use the engine's
  // output directly so the fixture is independent of distribution algorithms.
  std::mt19937 rng(0x39b8d21u);
  constexpr std::string_view letters =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ -_.:/";
  constexpr std::string_view escapes = "\"\\\n\t\r\b\f\"\\\n\t\\";
  for (auto& row : out.records) {
    auto& name = row.name;
    name.clear();
    const auto size = 120 + rng() % 193;
    while (name.size() < size) {
      for (auto n = rng() % 10; n; --n) name += letters[rng() % letters.size()];
      for (auto n = 1 + rng() % 6; n; --n)
        name += escapes[rng() % escapes.size()];
    }
  }
  return out;
}

}  // namespace hosq_bench
