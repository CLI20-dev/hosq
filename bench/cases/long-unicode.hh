#pragma once

#include <string_view>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto long_unicode() -> PlainDoc {
  auto out = mixed_types();
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    constexpr std::string_view kUnit = "観!";
    constexpr std::size_t kTextBytes = 4096;
    static_assert(kTextBytes % kUnit.size() == 0);
    row.name.clear();
    row.name.reserve(kTextBytes);
    while (row.name.size() < kTextBytes) row.name += kUnit;
  }
  return out;
}

}  // namespace hosq_bench
