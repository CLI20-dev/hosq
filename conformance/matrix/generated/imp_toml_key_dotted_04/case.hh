#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_dotted_04 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_top_0_1 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_arr_1_Elem_2_a_0_3_b_0_4 {
  hosq::Optional<"c", t::Int64> c_0;
  hosq::Optional<"d", t::Int64> d_1;
};

struct Schema_arr_1_Elem_2_a_0_3 {
  hosq::Optional<
      "b", Elem<scan::object | decode::to<Schema_arr_1_Elem_2_a_0_3_b_0_4> |
                    store::assign,
                encode::value>>
      b_0;
};

struct Schema_arr_1_Elem_2 {
  hosq::Optional<"a", Elem<scan::object | decode::to<Schema_arr_1_Elem_2_a_0_3> |
                               store::assign,
                           encode::value>>
      a_0;
};

struct Schema {
  hosq::Optional<"top",
                 Elem<scan::object | decode::to<Schema_top_0_1> | store::assign,
                      encode::value>>
      top_0;
  hosq::Optional<"arr",
                 t::Array<Elem<scan::object | decode::to<Schema_arr_1_Elem_2> |
                                   store::assign,
                               encode::value>>>
      arr_1;
};

}  // namespace matrix_cases::imp_toml_key_dotted_04
