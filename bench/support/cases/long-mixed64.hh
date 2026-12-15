#pragma once

#include <limits>
#include <random>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto long_mixed64() -> PlainDoc {
  auto out = mixed_types();
  std::mt19937 rng(3879);
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    row.scores.resize(i % 8 == 0 ? 128 + rng() % 257 : rng() % 9);
    for (std::size_t j = 0; j < row.scores.size(); ++j) {
      auto& v = row.scores[j];
      const auto low = static_cast<std::int64_t>(rng());
      switch ((i + j) % 4) {
        case 0:
          v = low % 256 - 128;
          break;
        case 1:
          v = low % 65536 - 32768;
          break;
        case 2:
          v = low - 2147483648LL;
          break;
        case 3:
          v = i % 2 == 0 ? std::numeric_limits<std::int64_t>::min() + low
                         : std::numeric_limits<std::int64_t>::max() - low;
          break;
      }
    }
  }
  return out;
}

}  // namespace hosq_bench
