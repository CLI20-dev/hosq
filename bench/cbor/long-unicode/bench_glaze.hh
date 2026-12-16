#pragma once

#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <glaze/cbor.hpp>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "record.hh"
#include "write/cbor/glaze_arrays.hh"

namespace hosq_bench::cbor_cases::long_unicode {

struct GlazeRecord {
  std::uint64_t id = 0;
  std::string name;
  std::int64_t count = 0;
  double ratio = 0.0;
  bool active = false;
  std::vector<std::int64_t> scores;
  std::vector<double> samples;
  bool operator==(const GlazeRecord&) const = default;
};

struct GlazeDoc {
  std::vector<GlazeRecord> records;
  bool operator==(const GlazeDoc&) const = default;
};

template <class Doc>
struct Glaze {
  struct Options : glz::opts {
    bool validate_trailing_whitespace = false;
  };

  static constexpr auto options = [] {
    Options value{};
    value.format = glz::CBOR;
    return value;
  }();

  static auto read(std::string_view wire) -> Doc {
    Doc doc;
    if (auto e = glz::read<options>(doc, wire)) {
      std::cerr << glz::format_error(e, wire) << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write(const auto& doc, std::string& out) {
    out.clear();
    if (auto e = glz::write<options>(doc, out)) {
      std::cerr << glz::format_error(e, out) << '\n';
      std::abort();
    }
  }

  static bool matches(const GlazeDoc& doc, const PlainDoc& expected) {
    if (doc.records.size() != expected.records.size()) return false;
    for (std::size_t i = 0; i < doc.records.size(); ++i) {
      const auto& x = doc.records[i];
      const auto& y = expected.records[i];
      if (x.id != y.id || x.name != y.name || x.count != y.count ||
          x.ratio != y.ratio || x.active != y.active || x.scores != y.scores ||
          x.samples != y.samples)
        return false;
    }
    return true;
  }
};

struct GlazeTyped : Glaze<GlazeDoc> {
  static auto prepare(const PlainDoc& p) {
    return cbor_bench::to_ordinary_cbor_doc(p);
  }
};

using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::cbor_cases::long_unicode
