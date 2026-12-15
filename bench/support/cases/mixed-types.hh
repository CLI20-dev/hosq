#pragma once

#include <cmath>
#include <utility>

#include "record.hh"

namespace hosq_bench {

inline constexpr std::size_t kRecordCount = 512;

inline auto mixed_types() -> PlainDoc {
  PlainDoc doc;
  doc.records.reserve(kRecordCount);
  for (std::size_t i = 0; i < kRecordCount; ++i) {
    PlainRecord r;
    r.id = 100000ULL + i * 17ULL;
    r.name = "record-" + std::to_string(i);
    r.count = static_cast<std::int64_t>(i) * 3 - 500;
    r.ratio = (static_cast<double>(i % 251) - 125.5) / 7.0;
    r.active = (i % 3) != 0;
    r.scores = {
        static_cast<std::int64_t>(i),
        static_cast<std::int64_t>(i * 2 - 10),
        static_cast<std::int64_t>(i * 3 + 7),
        static_cast<std::int64_t>(i * 4 - 100),
    };
    r.samples.reserve(5);
    for (std::size_t j = 0; j < 3 + i % 3; ++j) {
      const auto mantissa =
          (static_cast<double>((i * 17 + j * 49) % 997) - 498.5) / 17.0;
      const auto exponent = static_cast<int>((i + j * 5) % 33) - 16;
      r.samples.push_back(std::ldexp(mantissa, exponent));
    }
    doc.records.push_back(std::move(r));
  }
  return doc;
}

}  // namespace hosq_bench
