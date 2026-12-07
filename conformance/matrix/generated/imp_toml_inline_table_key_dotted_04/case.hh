#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_key_dotted_04 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_arr_0_Elem_1_t_0_2_a_0_3 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_0_Elem_1_t_0_2 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_arr_0_Elem_1_t_0_2_a_0_3> |
                    store::assign,
                encode::value>>
      a_0;
};

struct Schema_arr_0_Elem_1_T_1_4_a_0_5 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_0_Elem_1_T_1_4 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_arr_0_Elem_1_T_1_4_a_0_5> |
                    store::assign,
                encode::value>>
      a_0;
};

struct Schema_arr_0_Elem_1 {
  hosq::Optional<"t", Elem<scan::object | decode::to<Schema_arr_0_Elem_1_t_0_2> |
                               store::assign,
                           encode::value>>
      t_0;
  hosq::Optional<"T", Elem<scan::object | decode::to<Schema_arr_0_Elem_1_T_1_4> |
                               store::assign,
                           encode::value>>
      T_1;
};

struct Schema {
  hosq::Optional<"arr",
                 t::Array<Elem<scan::object | decode::to<Schema_arr_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      arr_0;
};

}  // namespace matrix_cases::imp_toml_inline_table_key_dotted_04
