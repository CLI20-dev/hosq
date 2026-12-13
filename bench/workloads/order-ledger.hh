#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct LineItem {
  std::string sku;
  std::uint16_t quantity;
  std::int64_t unit_cents;
};

struct LineItemFields {
  hosq::Field<"sku", t::OwnedString> sku;
  hosq::Field<"quantity", t::Uint16> quantity;
  hosq::Field<"unit_cents", t::Int64> unit_cents;
};

struct Order {
  std::int64_t order_number;
  std::string currency;
  bool paid;
  std::vector<LineItem> items;
};

struct OrderFields {
  hosq::Field<"order_number", t::Int64> order_number;
  hosq::Field<"currency", t::OwnedString> currency;
  hosq::Field<"paid", t::Bool> paid;
  hosq::Field<"items", t::Vector<Object<LineItemFields>>> items;
};

struct OrderLedger {
  std::string merchant;
  std::vector<Order> orders;
};

struct OrderLedgerFields {
  hosq::Field<"merchant", t::OwnedString> merchant;
  hosq::Field<"orders", t::Vector<Object<OrderFields>>> orders;
};

}  // namespace hosq_bench::workloads
