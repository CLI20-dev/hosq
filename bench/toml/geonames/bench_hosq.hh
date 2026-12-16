#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::toml_cases::geonames {

namespace t = hosq::types;

struct CityFields {
  hosq::Field<"id", t::Int64> id;
  hosq::Field<"name", t::String> name;
  hosq::Field<"ascii_name", t::String> ascii_name;
  hosq::Field<"latitude", t::Float64> latitude;
  hosq::Field<"longitude", t::Float64> longitude;
  hosq::Field<"country", t::String> country;
  hosq::Field<"population", t::Int64> population;
  hosq::Field<"timezone", t::String> timezone;
};

struct GeonamesFields {
  hosq::Field<"cities", t::Array<CityFields>> cities;
};

template <class Doc, class R = hosq::toml::Reader<>, class W = hosq::toml::Writer<>>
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

using HosqTyped = Hosq<GeonamesFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check = hosq::toml::Reader<hosq::toml::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<GeonamesFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check = hosq::toml::Writer<hosq::toml::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<GeonamesFields, hosq::toml::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check = Hosq<hosq::Dom, hosq::toml::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::toml_cases::geonames
