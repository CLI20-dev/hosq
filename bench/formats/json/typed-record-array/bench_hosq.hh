#pragma once

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"
#include "input.hh"

namespace hosq_bench::json_case {

namespace t = hosq::types;

struct JsonRecord {
  hosq::Try<hosq::Field<"active", t::Bool>> active;
  hosq::Try<hosq::Field<"count", t::Int64>> count;
  hosq::Try<hosq::Field<"id", t::Uint64>> id;
  hosq::Try<hosq::Field<"name", t::String>> name;
  hosq::Try<hosq::Field<"ratio", t::Float64>> ratio;
  hosq::Try<hosq::Field<"samples", t::Array<t::Float64>>> samples;
  hosq::Try<hosq::Field<"scores", t::Array<t::Int64>>> scores;
};

struct JsonDoc {
  hosq::Field<
      "records",
      t::Array<hosq::Elem<hosq::scan::object | hosq::decode::to<JsonRecord> |
                              hosq::store::assign,
                          hosq::encode::value>>>
      records;
};

struct Hosq {
  using Doc = JsonDoc;

  static auto prepare(const PlainDoc& plain) -> Doc {
    Doc doc;
    auto& rows = *doc.records;
    rows.reserve(plain.records.size());
    for (const auto& source : plain.records) {
      auto& row = rows.emplace_back();
      *row.active = source.active;
      *row.count = source.count;
      *row.id = source.id;
      *row.name = source.name;
      *row.ratio = source.ratio;
      *row.samples = source.samples;
      *row.scores = source.scores;
    }
    return doc;
  }

  static auto read(std::string_view wire) -> Doc {
    Doc doc;
    const auto err = hosq::parse<hosq::json::Reader<>>(doc, wire);
    if (err) {
      std::cerr << "HOSQ JSON read failed: " << err.detail << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }

  static void write(const Doc& doc, std::string& output) {
    output.clear();
    hosq::json::Writer<> writer(output);
    if (!hosq::encode_into(doc, writer)) {
      std::cerr << "HOSQ JSON write failed: " << writer.error().detail << '\n';
      std::abort();
    }
  }
};

}  // namespace hosq_bench::json_case
