#pragma once

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto escaped_text() -> PlainDoc {
  auto out = mixed_types();
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    const auto stem = row.name;
    for (std::size_t j = 0; j < 4 + i % 7; ++j)
      row.name += " 観測 α \"" + stem + "\" \\data/";
  }
  return out;
}

}  // namespace hosq_bench
