#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hosq_bench {

struct PlainRecord {
  std::uint64_t id = 0;
  std::string name;
  std::int64_t count = 0;
  double ratio = 0.0;
  bool active = false;
  std::vector<std::int64_t> scores;
  std::vector<double> samples;
};

struct PlainDoc {
  std::vector<PlainRecord> records;
};

inline constexpr std::size_t kRecordCount = 512;

inline auto make_plain_doc(std::size_t count = kRecordCount) -> PlainDoc {
  PlainDoc doc;
  doc.records.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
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
      const auto mantissa = (static_cast<double>((i * 17 + j * 49) % 997) -
                             498.5) / 17.0;
      const auto exponent = static_cast<int>((i + j * 5) % 33) - 16;
      r.samples.push_back(std::ldexp(mantissa, exponent));
    }
    doc.records.push_back(std::move(r));
  }
  return doc;
}

inline auto make_values(std::string_view name) -> PlainDoc {
  auto out = make_plain_doc();
  std::mt19937 rng(3879);
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    if (name == "sparse-short") {
      row.scores.resize(i % 3 == 0 ? 1 + (i / 3) % 4 : 0);
      for (auto& score : row.scores)
        score = static_cast<std::int64_t>(rng() % 256) - 128;
      row.samples.resize(i % 4 == 0 ? 1 + i % 3 : 0);
    } else if (name == "long-mixed64") {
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
            v = i % 2 == 0
                    ? std::numeric_limits<std::int64_t>::min() + low
                    : std::numeric_limits<std::int64_t>::max() - low;
            break;
        }
      }
    } else if (name == "long-ascii" || name == "long-escaped") {
      constexpr std::size_t kTextBytes = 4096;
      const auto stem = " measured flux " + row.name;
      row.name.reserve(kTextBytes + stem.size());
      while (row.name.size() < kTextBytes) row.name += stem;
      row.name.resize(kTextBytes);
      if (name == "long-escaped") {
        constexpr char escapes[] = {'"', '\\', '\n'};
        constexpr std::size_t kStride = 77;
        for (std::size_t j = 1; j < kTextBytes; j += kStride)
          row.name[j] = escapes[(i + j / kStride) % 3];
      }
    } else if (name == "long-unicode") {
      constexpr std::string_view kUnit = "観!";
      constexpr std::size_t kTextBytes = 4096;
      static_assert(kTextBytes % kUnit.size() == 0);
      row.name.clear();
      row.name.reserve(kTextBytes);
      while (row.name.size() < kTextBytes) row.name += kUnit;
    } else if (name == "escaped-text") {
      const auto stem = row.name;
      for (std::size_t j = 0; j < 4 + i % 7; ++j)
        row.name += " 観測 α \"" + stem + "\" \\data/";
    }
  }
  return out;
}

}  // namespace hosq_bench
