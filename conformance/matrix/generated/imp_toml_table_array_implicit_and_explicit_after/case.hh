#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_implicit_and_explicit_after {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_b_0_Elem_2 {
  hosq::Optional<"x", t::Int64> x_0;
};

struct Schema_a_0_1 {
  hosq::Optional<
      "b", t::Array<Elem<scan::object | decode::to<Schema_a_0_1_b_0_Elem_2> |
                             store::assign,
                         encode::value>>>
      b_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_toml_table_array_implicit_and_explicit_after
