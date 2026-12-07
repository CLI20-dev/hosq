#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::toml_array_of_tables {

using namespace hosq;
namespace t = hosq::types;

struct Schema_products_0_Elem_1_dim_2_2 {
  hosq::Optional<"w", t::Float64> w_0;
  hosq::Optional<"h", t::Float64> h_1;
};

struct Schema_products_0_Elem_1 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"sku", t::Int64> sku_1;
  hosq::Optional<
      "dim", Elem<scan::object | decode::to<Schema_products_0_Elem_1_dim_2_2> |
                      store::assign,
                  encode::value>>
      dim_2;
};

struct Schema {
  hosq::Optional<
      "products",
      t::Array<Elem<scan::object | decode::to<Schema_products_0_Elem_1> |
                        store::assign,
                    encode::value>>>
      products_0;
};

}  // namespace matrix_cases::toml_array_of_tables
