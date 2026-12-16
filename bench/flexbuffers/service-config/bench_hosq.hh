#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::flexbuffers_cases::service_config {

namespace t = hosq::types;

struct ListenerFields {
  hosq::Field<"host", t::String> host;
  hosq::Field<"port", t::Uint16> port;
  hosq::Field<"encrypted", t::Bool> encrypted;
};

struct PolicyFields {
  hosq::Field<"max_attempts", t::Uint32> max_attempts;
  hosq::Field<"backoff_ms", t::Uint32> backoff_ms;
};

struct ServiceConfigFields {
  hosq::Field<"service", t::String> service;
  hosq::Field<"listen", ListenerFields> listen;
  hosq::Field<"retry", PolicyFields> retry;
  hosq::Field<"enabled", t::Bool> enabled;
  hosq::Field<"origins", t::Array<t::String>> origins;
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

using HosqTyped = Hosq<ServiceConfigFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check =
    hosq::flexbuffers::Reader<hosq::flexbuffers::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<ServiceConfigFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check =
    hosq::flexbuffers::Writer<hosq::flexbuffers::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<ServiceConfigFields, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check =
    Hosq<hosq::Dom, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::flexbuffers_cases::service_config
