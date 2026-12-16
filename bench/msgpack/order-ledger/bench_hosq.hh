#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "consume.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::msgpack_cases::order_ledger {

namespace t = hosq::types;

struct LineItemFields {
  hosq::Field<"sku", t::String> sku;
  hosq::Field<"quantity", t::Uint16> quantity;
  hosq::Field<"unit_cents", t::Int64> unit_cents;
};

struct OrderFields {
  hosq::Field<"order_number", t::Int64> order_number;
  hosq::Field<"currency", t::String> currency;
  hosq::Field<"paid", t::Bool> paid;
  hosq::Field<"items", t::Array<LineItemFields>> items;
};

struct OrderLedgerFields {
  hosq::Field<"merchant", t::String> merchant;
  hosq::Field<"orders", t::Array<OrderFields>> orders;
};

template <class Doc, class R = hosq::msgpack::Reader<>, class W = hosq::msgpack::Writer<>>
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

using HosqTyped = Hosq<OrderLedgerFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check = hosq::msgpack::Reader<hosq::msgpack::ParseOption().check_utf8(false)>;
using TypedReadWithoutUtf8Check = Hosq<OrderLedgerFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check =
    hosq::msgpack::Writer<hosq::msgpack::WriterOptions{.check_utf8 = false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<OrderLedgerFields, hosq::msgpack::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check = Hosq<hosq::Dom, hosq::msgpack::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::msgpack_cases::order_ledger
