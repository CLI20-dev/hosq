#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::flexbuffers_cases::route_network {

namespace t = hosq::types;

struct StopFields {
  hosq::Field<"code", t::String> code;
  hosq::Field<"latitude", t::Float64> latitude;
  hosq::Field<"longitude", t::Float64> longitude;
};

struct RouteFields {
  hosq::Field<"line", t::String> line;
  hosq::Field<"accessible", t::Bool> accessible;
  hosq::Field<"stops", t::Array<t::String>> stops;
};

struct RouteNetworkFields {
  hosq::Field<"agency", t::String> agency;
  hosq::Field<"stops", t::Array<StopFields>> stops;
  hosq::Field<"routes", t::Array<RouteFields>> routes;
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

using HosqTyped = Hosq<RouteNetworkFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check =
    hosq::flexbuffers::Reader<hosq::flexbuffers::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<RouteNetworkFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check =
    hosq::flexbuffers::Writer<hosq::flexbuffers::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<RouteNetworkFields, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check =
    Hosq<hosq::Dom, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::flexbuffers_cases::route_network
