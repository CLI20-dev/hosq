#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::cbor_cases::station_window {

namespace t = hosq::types;

struct StationWindowFields {
  hosq::Field<"station_code", t::String> station_code;
  hosq::Field<"first_epoch_ms", t::Int64> first_epoch_ms;
  hosq::Field<"sample_period_ms", t::Uint32> sample_period_ms;
  hosq::Field<"celsius", hosq::cbor::TypedArray<t::Float64>> celsius;
  hosq::Field<"pressure_pa", hosq::cbor::TypedArray<t::Int32>> pressure_pa;
  hosq::Field<"quality_flags", hosq::cbor::TypedArray<t::Int32>> quality_flags;
};

template <class Doc, class R = hosq::cbor::Reader<>, class W = hosq::cbor::Writer<>>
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

using HosqTyped = Hosq<StationWindowFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check = hosq::cbor::Reader<hosq::cbor::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<StationWindowFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check = hosq::cbor::Writer<hosq::cbor::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<StationWindowFields, hosq::cbor::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check = Hosq<hosq::Dom, hosq::cbor::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::cbor_cases::station_window
