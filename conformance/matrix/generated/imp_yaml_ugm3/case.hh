#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_ugm3 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_bill_to_2_1_address_2_2 {
  hosq::Optional<"lines", t::String> lines_0;
  hosq::Optional<"city", t::String> city_1;
  hosq::Optional<"state", t::String> state_2;
  hosq::Optional<"postal", t::Int64> postal_3;
};

struct Schema_bill_to_2_1 {
  hosq::Optional<"given", t::String> given_0;
  hosq::Optional<"family", t::String> family_1;
  hosq::Optional<"address",
                 Elem<scan::object | decode::to<Schema_bill_to_2_1_address_2_2> |
                          store::assign,
                      encode::value>>
      address_2;
};

struct Schema_ship_to_3_3_address_2_4 {
  hosq::Optional<"lines", t::String> lines_0;
  hosq::Optional<"city", t::String> city_1;
  hosq::Optional<"state", t::String> state_2;
  hosq::Optional<"postal", t::Int64> postal_3;
};

struct Schema_ship_to_3_3 {
  hosq::Optional<"given", t::String> given_0;
  hosq::Optional<"family", t::String> family_1;
  hosq::Optional<"address",
                 Elem<scan::object | decode::to<Schema_ship_to_3_3_address_2_4> |
                          store::assign,
                      encode::value>>
      address_2;
};

struct Schema_product_4_Elem_5 {
  hosq::Optional<"sku", t::String> sku_0;
  hosq::Optional<"quantity", t::Int64> quantity_1;
  hosq::Optional<"description", t::String> description_2;
  hosq::Optional<"price", t::Int64> price_3;
};

struct Schema {
  hosq::Optional<"invoice", t::Int64> invoice_0;
  hosq::Optional<"date", t::String> date_1;
  hosq::Optional<"bill-to", Elem<scan::object | decode::to<Schema_bill_to_2_1> |
                                     store::assign,
                                 encode::value>>
      bill_to_2;
  hosq::Optional<"ship-to", Elem<scan::object | decode::to<Schema_ship_to_3_3> |
                                     store::assign,
                                 encode::value>>
      ship_to_3;
  hosq::Optional<
      "product",
      t::Array<Elem<scan::object | decode::to<Schema_product_4_Elem_5> |
                        store::assign,
                    encode::value>>>
      product_4;
  hosq::Optional<"tax", t::Float64> tax_5;
  hosq::Optional<"total", t::Float64> total_6;
  hosq::Optional<"comments", t::String> comments_7;
};

}  // namespace matrix_cases::imp_yaml_ugm3
