#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_array_03 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_b_0_1 {
  hosq::Optional<"a", t::Array<t::Int64>> a_0;
  hosq::Optional<"b", t::Array<t::Int64>> b_1;
};

struct Schema {
  hosq::Optional<"b",
                 Elem<scan::object | decode::to<Schema_b_0_1> | store::assign,
                      encode::value>>
      b_0;
};

}  // namespace matrix_cases::imp_toml_inline_table_array_03
