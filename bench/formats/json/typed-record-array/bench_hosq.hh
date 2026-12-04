#pragma once

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/hosq.hh"
#include "hosq/json/reader.hh"
#include "hosq/json/writer.hh"
#include "input.hh"

namespace hosq_bench::json_case {

namespace t = hosq::types;
namespace v = t::value;

struct JsonRecord {
  t::Try<t::Bool<"active">> active;
  t::Try<t::Int64<"count">> count;
  t::Try<t::Uint64<"id">> id;
  t::Try<t::String<"name">> name;
  t::Try<t::Float64<"ratio">> ratio;
  t::Try<t::Array<"samples", v::Float64>> samples;
  t::Try<t::Array<"scores", v::Int64>> scores;
};

struct JsonDoc {
  t::Array<"records",
           hosq::Elem<hosq::scan::object | hosq::decode::to<JsonRecord> |
                          hosq::store::assign,
                      hosq::encode::value>>
      records;
};

struct Hosq {
  using Doc = JsonDoc;

  static auto prepare(const PlainDoc& plain) -> Doc {
    Doc doc;
    auto& rows = (*doc.records).emplace();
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
    const auto err = hosq::decode_document_into<hosq::json::Reader<>>(doc, wire);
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
