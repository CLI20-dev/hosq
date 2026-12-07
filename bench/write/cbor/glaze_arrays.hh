#pragma once

#include <cstdint>
#include <cstdlib>
#include <glaze/cbor.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "record.hh"

namespace hosq_bench::cbor_bench {

// Use a vector-backed noncontiguous range interface, matching the ordinary
// CBOR arrays in input.cbor. Glaze defaults to RFC 8746 tags for contiguous
// numeric ranges. The backing vector stays owned; this changes only the wire
// representation selected by Glaze.
template <class T>
class OrdinaryCborArray {
 public:
  using value_type = T;

  auto begin() const { return values_.begin(); }

  auto end() const { return values_.end(); }

  auto size() const { return values_.size(); }

  void assign(const std::vector<value_type>& values) { values_ = values; }

 private:
  std::vector<value_type> values_;
};

struct OrdinaryCborRecord {
  bool active;
  std::int64_t count;
  std::uint64_t id;
  std::string name;
  double ratio;
  OrdinaryCborArray<double> samples;
  OrdinaryCborArray<std::int64_t> scores;
};

struct OrdinaryCborDoc {
  std::vector<OrdinaryCborRecord> records;
};

inline auto to_ordinary_cbor_doc(const PlainDoc& input) -> OrdinaryCborDoc {
  OrdinaryCborDoc out;
  out.records.reserve(input.records.size());
  for (const auto& r : input.records) {
    auto& row = out.records.emplace_back(
        OrdinaryCborRecord{r.active, r.count, r.id, r.name, r.ratio, {}, {}});
    row.samples.assign(r.samples);
    row.scores.assign(r.scores);
  }
  return out;
}

}  // namespace hosq_bench::cbor_bench
