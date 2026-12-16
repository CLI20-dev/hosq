#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::cbor_cases::translation_map {

namespace t = hosq::types;

struct TranslationMapFields {
  hosq::Field<"locale", t::String> locale;
  hosq::Field<"fallback_locale", t::String> fallback_locale;
  hosq::Field<"messages", t::Mapping<t::String, t::String>> messages;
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

using HosqTyped = Hosq<TranslationMapFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check = hosq::cbor::Reader<hosq::cbor::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<TranslationMapFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check = hosq::cbor::Writer<hosq::cbor::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<TranslationMapFields, hosq::cbor::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check = Hosq<hosq::Dom, hosq::cbor::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::cbor_cases::translation_map
