#pragma once

#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "input.hh"

namespace hosq_bench::toml_typed_record_array {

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

  static auto read(std::string_view input) -> HosqDoc {
    HosqDoc doc;
    if (hosq::parse<hosq::toml::Reader<>>(doc, input)) std::abort();
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static void write(const HosqDoc& doc, std::string& output) {
    output.clear();
    hosq::toml::Writer<> writer(output);
    if (!hosq::encode_into(doc, writer)) std::abort();
  }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::toml_typed_record_array
