#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_inline_table_2 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_product_0_1_type_0_2 {
  hosq::Optional<"name", t::String> name_0;
};

struct Schema_product_0_1 {
  hosq::Optional<"type",
                 Elem<scan::object | decode::to<Schema_product_0_1_type_0_2> |
                          store::assign,
                      encode::value>>
      type_0;
};

struct Schema {
  hosq::Optional<"product", Elem<scan::object | decode::to<Schema_product_0_1> |
                                     store::assign,
                                 encode::value>>
      product_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_inline_table_2
