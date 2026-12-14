#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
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
  bool operator==(const PlainRecord&) const = default;
};

struct PlainDoc {
  std::vector<PlainRecord> records;
  bool operator==(const PlainDoc&) const = default;
};

}  // namespace hosq_bench
