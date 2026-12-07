#pragma once

#include <random>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto sparse_short() -> PlainDoc {
  auto out = mixed_types();
  std::mt19937 rng(3879);
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    row.scores.resize(i % 3 == 0 ? 1 + (i / 3) % 4 : 0);
    for (auto& score : row.scores)
      score = static_cast<std::int64_t>(rng() % 256) - 128;
    row.samples.resize(i % 4 == 0 ? 1 + i % 3 : 0);
  }
  return out;
}

}  // namespace hosq_bench
