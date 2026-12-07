#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_array_of_tables_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_products_0_1_E0_2 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"sku", t::Int64> sku_1;
};

struct Schema_products_0_1_E2_3 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"sku", t::Int64> sku_1;
  hosq::Optional<"color", t::String> color_2;
};

struct Schema_products_0_1 {
  Elem<scan::object | decode::to<Schema_products_0_1_E0_2> | store::assign,
       encode::value>
      e_0;
  t::Mapping<t::String, t::Int64> e_1;
  Elem<scan::object | decode::to<Schema_products_0_1_E2_3> | store::assign,
       encode::value>
      e_2;
};

struct Schema {
  hosq::Optional<"products", Elem<scan::array | decode::to<Schema_products_0_1> |
                                      store::assign,
                                  encode::value>>
      products_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_array_of_tables_0
