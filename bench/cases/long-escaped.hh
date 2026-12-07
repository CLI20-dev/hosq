#pragma once

#include "cases/long-ascii.hh"

namespace hosq_bench {

inline auto long_escaped() -> PlainDoc {
  auto out = long_ascii();
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    constexpr char escapes[] = {'"', '\\', '\n'};
    constexpr std::size_t kStride = 77;
    for (std::size_t j = 1; j < row.name.size(); j += kStride)
      row.name[j] = escapes[(i + j / kStride) % 3];
  }
  return out;
}

}  // namespace hosq_bench
