#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_key_dotted_05 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_arr_1_0_Elem_1_a_0_2 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_1_0_Elem_1 {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_arr_1_0_Elem_1_a_0_2> |
                          store::assign,
                      encode::value>>
      a_0;
};

struct Schema_arr_2_1_3_E1_4_a_0_5 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_2_1_3_E1_4 {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_arr_2_1_3_E1_4_a_0_5> |
                          store::assign,
                      encode::value>>
      a_0;
};

struct Schema_arr_2_1_3 {
  t::String e_0;
  Elem<scan::object | decode::to<Schema_arr_2_1_3_E1_4> | store::assign,
       encode::value>
      e_1;
};

struct Schema_arr_3_2_Elem_6_a_0_7 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_3_2_Elem_6 {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_arr_3_2_Elem_6_a_0_7> |
                          store::assign,
                      encode::value>>
      a_0;
};

struct Schema_arr_4_3_8_E1_9_a_0_10 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_4_3_8_E1_9 {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_arr_4_3_8_E1_9_a_0_10> |
                          store::assign,
                      encode::value>>
      a_0;
};

struct Schema_arr_4_3_8_E2_11_a_0_12 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_arr_4_3_8_E2_11 {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_arr_4_3_8_E2_11_a_0_12> |
                          store::assign,
                      encode::value>>
      a_0;
};

struct Schema_arr_4_3_8 {
  t::String e_0;
  Elem<scan::object | decode::to<Schema_arr_4_3_8_E1_9> | store::assign,
       encode::value>
      e_1;
  Elem<scan::object | decode::to<Schema_arr_4_3_8_E2_11> | store::assign,
       encode::value>
      e_2;
};

struct Schema {
  hosq::Optional<"arr-1",
                 t::Array<Elem<scan::object | decode::to<Schema_arr_1_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      arr_1_0;
  hosq::Optional<"arr-2",
                 Elem<scan::array | decode::to<Schema_arr_2_1_3> | store::assign,
                      encode::value>>
      arr_2_1;
  hosq::Optional<"arr-3",
                 t::Array<Elem<scan::object | decode::to<Schema_arr_3_2_Elem_6> |
                                   store::assign,
                               encode::value>>>
      arr_3_2;
  hosq::Optional<"arr-4",
                 Elem<scan::array | decode::to<Schema_arr_4_3_8> | store::assign,
                      encode::value>>
      arr_4_3;
};

}  // namespace matrix_cases::imp_toml_inline_table_key_dotted_05
