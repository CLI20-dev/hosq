#pragma once

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/json/reader.hh"
#include "hosq/json/writer.hh"
#include "workload.hh"

namespace hosq_bench::json_case {

struct JsonRecord {
  t::Try<t::Bool<"active">> active;
  t::Try<t::Int64<"count">> count;
  t::Try<t::Uint64<"id">> id;
  t::Try<t::String<"name">> name;
  // JSON has one number grammar. Glaze may emit an integral-valued
  // double as an integer token; accept its equal value here.
  using Number = hosq::Elem<hosq::scan::scalar | hosq::decode::number<double> |
                                hosq::store::assign,
                            hosq::encode::value>;
  t::Try<t::Field<"ratio", Number>> ratio;
  t::Try<t::Array<"samples", Number>> samples;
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

  static constexpr bool supports_reserve = true;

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

  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string output;
    output.reserve(reserve);
    return output;
  }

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
