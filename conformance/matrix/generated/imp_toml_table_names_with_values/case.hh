#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_names_with_values {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_b_0_2_c_0_3 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_a_0_1_b_0_2 {
  hosq::Optional<"c", Elem<scan::object | decode::to<Schema_a_0_1_b_0_2_c_0_3> |
                               store::assign,
                           encode::value>>
      c_0;
};

struct Schema_a_0_1_b_c_1_4 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_a_0_1_d_e_2_5 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_a_0_1__x__3_6 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_a_0_1 {
  hosq::Optional<
      "b", Elem<scan::object | decode::to<Schema_a_0_1_b_0_2> | store::assign,
                encode::value>>
      b_0;
  hosq::Optional<"b.c", Elem<scan::object | decode::to<Schema_a_0_1_b_c_1_4> |
                                 store::assign,
                             encode::value>>
      b_c_1;
  hosq::Optional<"d.e", Elem<scan::object | decode::to<Schema_a_0_1_d_e_2_5> |
                                 store::assign,
                             encode::value>>
      d_e_2;
  hosq::Optional<" x ", Elem<scan::object | decode::to<Schema_a_0_1__x__3_6> |
                                 store::assign,
                             encode::value>>
      _x__3;
};

struct Schema_d_1_7_e_0_8_f_0_9 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_d_1_7_e_0_8 {
  hosq::Optional<"f", Elem<scan::object | decode::to<Schema_d_1_7_e_0_8_f_0_9> |
                               store::assign,
                           encode::value>>
      f_0;
};

struct Schema_d_1_7 {
  hosq::Optional<
      "e", Elem<scan::object | decode::to<Schema_d_1_7_e_0_8> | store::assign,
                encode::value>>
      e_0;
};

struct Schema_g_2_10_h_0_11_i_0_12 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_g_2_10_h_0_11 {
  hosq::Optional<"i",
                 Elem<scan::object | decode::to<Schema_g_2_10_h_0_11_i_0_12> |
                          store::assign,
                      encode::value>>
      i_0;
};

struct Schema_g_2_10 {
  hosq::Optional<
      "h", Elem<scan::object | decode::to<Schema_g_2_10_h_0_11> | store::assign,
                encode::value>>
      h_0;
};

struct Schema_j_3_13___0_14_l_0_15 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_j_3_13___0_14 {
  hosq::Optional<"l",
                 Elem<scan::object | decode::to<Schema_j_3_13___0_14_l_0_15> |
                          store::assign,
                      encode::value>>
      l_0;
};

struct Schema_j_3_13 {
  hosq::Optional<
      "\312\236",
      Elem<scan::object | decode::to<Schema_j_3_13___0_14> | store::assign,
           encode::value>>
      __0;
};

struct Schema_x_4_16_f_1_0_17_f_2_0_18 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_x_4_16_f_1_0_17 {
  hosq::Optional<
      "2", Elem<scan::object | decode::to<Schema_x_4_16_f_1_0_17_f_2_0_18> |
                    store::assign,
                encode::value>>
      f_2_0;
};

struct Schema_x_4_16 {
  hosq::Optional<"1", Elem<scan::object | decode::to<Schema_x_4_16_f_1_0_17> |
                               store::assign,
                           encode::value>>
      f_1_0;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
  hosq::Optional<"d",
                 Elem<scan::object | decode::to<Schema_d_1_7> | store::assign,
                      encode::value>>
      d_1;
  hosq::Optional<"g",
                 Elem<scan::object | decode::to<Schema_g_2_10> | store::assign,
                      encode::value>>
      g_2;
  hosq::Optional<"j",
                 Elem<scan::object | decode::to<Schema_j_3_13> | store::assign,
                      encode::value>>
      j_3;
  hosq::Optional<"x",
                 Elem<scan::object | decode::to<Schema_x_4_16> | store::assign,
                      encode::value>>
      x_4;
};

}  // namespace matrix_cases::imp_toml_table_names_with_values
