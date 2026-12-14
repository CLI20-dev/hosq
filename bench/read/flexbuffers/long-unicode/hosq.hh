#pragma once

#include <cstdlib>
#include <hosq.hh>
#include <iostream>
#include <string_view>

#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"

namespace hosq_bench::read_flexbuffers::long_unicode {

namespace t = hosq::types;

struct HosqRecord {
  hosq::Field<"active", t::Bool> active;
  hosq::Field<"count", t::Int64> count;
  hosq::Field<"id", t::Uint64> id;
  hosq::Field<"name", t::OwnedString> name;
  hosq::Field<"ratio", t::Float64> ratio;
  hosq::Field<"samples", t::Vector<t::Float64>> samples;
  hosq::Field<"scores", t::Vector<t::Int64>> scores;
};

struct HosqDocument {
  hosq::Field<
      "records",
      t::Vector<hosq::Elem<hosq::scan::object | hosq::decode::to<HosqRecord> |
                               hosq::store::assign,
                           hosq::encode::value>>>
      records;
};

template <class Document>
struct HosqReader : HosqCodec<hosq::flexbuffers::Reader<>,
                              hosq::flexbuffers::Writer<>, Document> {
  static auto read(std::string_view wire) -> Document {
    Document doc;
    if (auto error = hosq::parse<hosq::flexbuffers::Reader<>>(doc, wire)) {
      std::cerr << error.detail << '\n';
      std::abort();
    }
    return doc;
  }
};

}  // namespace hosq_bench::read_flexbuffers::long_unicode
