#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/hosq.hh"
#include "workloads/run.hh"

namespace hosq_bench::msgpack_cases::station_window {

namespace t = hosq::types;

struct StationWindowFields {
  hosq::Field<"station_code", t::String> station_code;
  hosq::Field<"first_epoch_ms", t::Int64> first_epoch_ms;
  hosq::Field<"sample_period_ms", t::Uint32> sample_period_ms;
  hosq::Field<"celsius", t::Array<t::Float64>> celsius;
  hosq::Field<"pressure_pa", t::Array<t::Int32>> pressure_pa;
  hosq::Field<"quality_flags", t::Array<t::Int32>> quality_flags;
};

template <class Doc, class R = hosq::msgpack::Reader<>,
          class W = hosq::msgpack::Writer<>>
struct Hosq {
  using Writer = W;

  static auto read_target(std::string_view wire) -> hosq::Document<Doc> {
    hosq::Document<Doc> doc;
    doc.assign(wire);
    if (auto e = hosq::parse<R>(doc)) {
      std::cerr << e.detail << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write_target(const hosq::Document<Doc>& doc, std::string& out) {
    write_target(*doc, out);
  }

  static void write_target(const Doc& doc, std::string& out) {
    out.clear();
    if (auto error = hosq::dump<W>(doc, out)) {
      std::cerr << error.detail << '\n';
      std::abort();
    }
  }

  static auto semantic(const hosq::Document<Doc>& doc) {
    std::string bytes;
    if (auto error = hosq::dump<hosq::json::Writer<>>(*doc, bytes))
      throw std::runtime_error(std::string(error.detail));
    return nlohmann::json::parse(bytes);
  }
};

using HosqTyped = Hosq<StationWindowFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check =
    hosq::msgpack::Reader<hosq::msgpack::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check =
    Hosq<StationWindowFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check =
    hosq::msgpack::Writer<hosq::msgpack::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<StationWindowFields, hosq::msgpack::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check =
    Hosq<hosq::Dom, hosq::msgpack::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::msgpack_cases::station_window
