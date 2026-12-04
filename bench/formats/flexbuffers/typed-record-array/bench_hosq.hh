#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/flexbuffers/reader.hh"
#include "hosq/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "input.hh"

namespace hosq_bench::typed_record_array {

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
    auto& rows = (*doc.records).emplace();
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
    if (auto err = hosq::decode_into<hosq::flexbuffers::Reader<>>(doc, wire)) {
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
