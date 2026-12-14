#pragma once

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>

#include "hosq/hosq.hh"
#include "record.hh"

namespace hosq_bench {
namespace t = hosq::types;

struct HosqRecord {
  hosq::Field<"active", t::Bool> active;
  hosq::Field<"count", t::Int64> count;
  hosq::Field<"id", t::Uint64> id;
  hosq::Field<"name", t::String> name;
  hosq::Field<"ratio", t::Float64> ratio;
  hosq::Field<"samples", t::Array<t::Float64>> samples;
  hosq::Field<"scores", t::Array<t::Int64>> scores;
};

struct HosqDoc {
  hosq::Field<
      "records",
      t::Array<hosq::Elem<hosq::scan::object | hosq::decode::to<HosqRecord> |
                              hosq::store::assign,
                          hosq::encode::value>>>
      records;
};

inline bool matches(const auto& doc, const PlainDoc& p) {
  if (doc.records->size() != p.records.size()) return false;
  for (std::size_t i = 0; i < p.records.size(); ++i) {
    const auto& a = (*doc.records)[i];
    const auto& b = p.records[i];
    if (*a.id != b.id || *a.active != b.active || *a.name != b.name ||
        *a.ratio != b.ratio || *a.count != b.count ||
        !std::ranges::equal(*a.scores, b.scores) ||
        !std::ranges::equal(*a.samples, b.samples))
      return false;
  }
  return true;
}

template <class R, class W, class Doc>
struct HosqCodec {
  using Writer = W;

  static auto read(std::string_view wire) -> hosq::Document<Doc> {
    hosq::Document<Doc> doc;
    doc.assign(wire);
    if (auto e = hosq::parse<R>(doc)) {
      std::cerr << e.detail << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write(const hosq::Document<Doc>& doc, std::string& out) {
    write(*doc, out);
  }

  static void write(const Doc& doc, std::string& out) {
    out.clear();
    if (auto error = hosq::dump<W>(doc, out)) {
      std::cerr << error.detail << '\n';
      std::abort();
    }
  }
};

}  // namespace hosq_bench
