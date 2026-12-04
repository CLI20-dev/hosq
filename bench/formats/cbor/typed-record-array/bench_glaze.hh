#pragma once

#include <cstdint>
#include <cstdlib>
#include <glaze/cbor.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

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

inline auto decode_glaze(std::string_view input) -> PlainDoc {
  PlainDoc doc;
  if (glz::read_cbor(doc, input)) {
    std::cerr << "Glaze CBOR decode failed\n";
    std::abort();
  }
  return doc;
}

inline auto encode_glaze(const OrdinaryCborDoc& doc, std::string& out)
    -> std::size_t {
  out.clear();
  if (glz::write_cbor(doc, out)) {
    std::cerr << "Glaze CBOR encode failed\n";
    std::abort();
  }
  return out.size();
}

struct NativeGlaze {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> OrdinaryCborDoc {
    return to_ordinary_cbor_doc(doc);
  }

  static auto read(std::string_view wire) -> PlainDoc {
    return decode_glaze(wire);
  }

  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string out;
    if (reserve != 0) out.reserve(reserve);
    return out;
  }

  static void write(const OrdinaryCborDoc& doc, std::string& out) {
    encode_glaze(doc, out);
  }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

}  // namespace hosq_bench::typed_record_array
