#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "input.hh"

namespace hosq_bench::typed_record_array {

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
    auto& rows = *doc.records;
    rows.reserve(plain.records.size());
    for (const auto& source : plain.records) {
      HosqRecord row;
      *row.id = source.id;
      *row.name = source.name;
      *row.count = source.count;
      *row.ratio = source.ratio;
      *row.active = source.active;
      *row.samples = source.samples;
      *row.scores = source.scores;
      rows.push_back(std::move(row));
    }
    return doc;
  }

  static auto read(std::string_view wire) -> HosqDoc {
    HosqDoc doc;
    if (auto err = hosq::parse<hosq::flexbuffers::Reader<>>(doc, wire)) {
      std::cerr << "HOSQ FlexBuffers decode failed: " << err.detail << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static void write(const HosqDoc& doc, std::string& output) {
    output.clear();
    hosq::flexbuffers::Writer<> writer(output);
    if (!hosq::encode_into(doc, writer)) {
      std::cerr << "HOSQ FlexBuffers encode failed: " << writer.error().detail
                << '\n';
      std::abort();
    }
  }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::typed_record_array
