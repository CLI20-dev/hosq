#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/hosq.hh"
#include "input.hh"

namespace hosq_bench::bson_typed_record_array {

namespace t = hosq::types;
namespace v = hosq::types::value;

struct HosqRecord {
  t::Bool<"active"> active;
  t::Int64<"count"> count;
  t::Uint64<"id"> id;
  t::String<"name"> name;
  t::Float64<"ratio"> ratio;
  t::Array<"samples", v::Float64> samples;
  t::Array<"scores", v::Int64> scores;
};

struct HosqDoc {
  t::Array<"records",
           hosq::Elem<hosq::scan::object | hosq::decode::to<HosqRecord> |
                          hosq::store::assign,
                      hosq::encode::value>>
      records;
};

struct Hosq {
  static auto prepare(const PlainDoc& plain) -> HosqDoc {
    HosqDoc doc;
    auto& out = (*doc.records).emplace();
    out.reserve(plain.records.size());
    for (const auto& r : plain.records) {
      HosqRecord row;
      *row.id = r.id;
      *row.name = r.name;
      *row.count = r.count;
      *row.ratio = r.ratio;
      *row.active = r.active;
      *row.samples = r.samples;
      *row.scores = r.scores;
      out.push_back(std::move(row));
    }
    return doc;
  }

  static auto read(std::string_view wire) -> HosqDoc {
    HosqDoc doc;
    if (auto err = hosq::decode_into<hosq::bson::Reader<>>(doc, wire)) {
      std::cerr << "HOSQ BSON decode failed: " << err.detail << "\n";
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static void write(const HosqDoc& doc, std::string& out) {
    out.clear();
    hosq::bson::Writer<> writer(out);
    if (!hosq::encode_into(doc, writer)) {
      std::cerr << "HOSQ BSON encode failed: " << writer.error().detail << "\n";
      std::abort();
    }
  }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

}  // namespace hosq_bench::bson_typed_record_array
