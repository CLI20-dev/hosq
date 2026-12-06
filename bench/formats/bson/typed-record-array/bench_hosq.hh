#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/hosq.hh"
#include "input.hh"

namespace hosq_bench::bson_typed_record_array {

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

struct Hosq {
  static auto prepare(const PlainDoc& plain) -> HosqDoc {
    HosqDoc doc;
    auto& out = *doc.records;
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
    if (auto err = hosq::parse<hosq::bson::Reader<>>(doc, wire)) {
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
