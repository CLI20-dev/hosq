#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::flexbuffers_cases::natural_earth {

namespace t = hosq::types;

struct CrsPropertiesFields {
  hosq::Field<"name", t::String> name;
};

struct CrsFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"properties", CrsPropertiesFields> properties;
};

struct LandPropertiesFields {
  hosq::Field<"scalerank", t::Int64> scalerank;
  hosq::Field<"featurecla", t::String> featurecla;
  hosq::Field<"min_zoom", t::Float64> min_zoom;
};

struct GeometryFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"coordinates", t::Array<t::Array<t::Array<t::Float64>>>> coordinates;
};

struct FeatureFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"properties", LandPropertiesFields> properties;
  hosq::Field<"bbox", t::Array<t::Float64>> bbox;
  hosq::Field<"geometry", GeometryFields> geometry;
};

struct NaturalEarthFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"name", t::String> name;
  hosq::Field<"crs", CrsFields> crs;
  hosq::Field<"features", t::Array<FeatureFields>> features;
  hosq::Field<"bbox", t::Array<t::Float64>> bbox;
};

template <class Doc, class R = hosq::flexbuffers::Reader<>, class W = hosq::flexbuffers::Writer<>>
struct Hosq {
  using Writer = W;

  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      hosq::Document<Doc> doc;
      doc.assign(wire);
      if (auto e = hosq::parse<R>(doc)) {
        std::cerr << e.detail << '\n';
        std::abort();
      }
      consume(state, doc);
    }
  }

  static void write_target(auto& state, const hosq::Document<Doc>& doc) {
    for (auto _ : state) {
      std::string out;
      if (auto error = hosq::dump<W>(doc, out)) {
        std::cerr << error.detail << '\n';
        std::abort();
      }
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> hosq::Document<Doc> {
    hosq::Document<Doc> doc;
    doc.assign(wire);
    if (auto e = hosq::parse<R>(doc)) {
      std::cerr << e.detail << '\n';
      std::abort();
    }
    return doc;
  }
};

using HosqTyped = Hosq<NaturalEarthFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check =
    hosq::flexbuffers::Reader<hosq::flexbuffers::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<NaturalEarthFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check =
    hosq::flexbuffers::Writer<hosq::flexbuffers::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<NaturalEarthFields, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check =
    Hosq<hosq::Dom, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::flexbuffers_cases::natural_earth
