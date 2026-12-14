#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_table_array {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_Elem_1_b_0_Elem_2_c_0_3 {
  hosq::Optional<"d", t::String> d_0;
};

struct Schema_a_0_Elem_1_b_0_Elem_2 {
  hosq::Optional<
      "c", Elem<scan::object | decode::to<Schema_a_0_Elem_1_b_0_Elem_2_c_0_3> |
                    store::assign,
                encode::value>>
      c_0;
};

struct Schema_a_0_Elem_1 {
  hosq::Optional<
      "b",
      t::Array<Elem<scan::object | decode::to<Schema_a_0_Elem_1_b_0_Elem_2> |
                        store::assign,
                    encode::value>>>
      b_0;
};

struct Schema {
  hosq::Optional<
      "a",
      t::Array<Elem<scan::object | decode::to<Schema_a_0_Elem_1> | store::assign,
                    encode::value>>>
      a_0;
};

}  // namespace matrix_cases::imp_toml_table_array_table_array
