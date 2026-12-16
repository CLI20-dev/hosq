#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "workloads/run.hh"

namespace hosq_bench::flexbuffers_cases::order_ledger {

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

template <class Doc, class R = hosq::flexbuffers::Reader<>,
          class W = hosq::flexbuffers::Writer<>>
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

using HosqTyped = Hosq<OrderLedgerFields>;
using HosqDom = Hosq<hosq::Dom>;
using ReaderWithoutUtf8Check =
    hosq::flexbuffers::Reader<hosq::flexbuffers::ParseOption().check_utf8(
        false)>;
using TypedReadWithoutUtf8Check =
    Hosq<OrderLedgerFields, ReaderWithoutUtf8Check>;
using DomReadWithoutUtf8Check = Hosq<hosq::Dom, ReaderWithoutUtf8Check>;
using WriterWithoutUtf8Check =
    hosq::flexbuffers::Writer<hosq::flexbuffers::WriterOptions{.check_utf8 =
                                                                   false}>;
using TypedWriteWithoutUtf8Check =
    Hosq<OrderLedgerFields, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;
using DomWriteWithoutUtf8Check =
    Hosq<hosq::Dom, hosq::flexbuffers::Reader<>, WriterWithoutUtf8Check>;

}  // namespace hosq_bench::flexbuffers_cases::order_ledger
