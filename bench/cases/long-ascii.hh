#pragma once

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto long_ascii() -> PlainDoc {
  auto out = mixed_types();
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    constexpr std::size_t kTextBytes = 4096;
    const auto stem = " measured flux " + row.name;
    row.name.reserve(kTextBytes + stem.size());
    while (row.name.size() < kTextBytes) row.name += stem;
    row.name.resize(kTextBytes);
  }
  return out;
}

}  // namespace hosq_bench
