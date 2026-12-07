#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_key_dotted_01 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_a_0_2 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_a_0_1 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_a_0_1_a_0_2> | store::assign,
                encode::value>>
      a_0;
};

struct Schema_b_1_3_a_0_4 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_b_1_3 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_b_1_3_a_0_4> | store::assign,
                encode::value>>
      a_0;
};

struct Schema_c_2_5_a_0_6 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_c_2_5 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_c_2_5_a_0_6> | store::assign,
                encode::value>>
      a_0;
};

struct Schema_d_3_7_a_0_8 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_d_3_7 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_d_3_7_a_0_8> | store::assign,
                encode::value>>
      a_0;
};

struct Schema_e_4_9_a_0_10 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_e_4_9 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_e_4_9_a_0_10> | store::assign,
                encode::value>>
      a_0;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
  hosq::Optional<"b",
                 Elem<scan::object | decode::to<Schema_b_1_3> | store::assign,
                      encode::value>>
      b_1;
  hosq::Optional<"c",
                 Elem<scan::object | decode::to<Schema_c_2_5> | store::assign,
                      encode::value>>
      c_2;
  hosq::Optional<"d",
                 Elem<scan::object | decode::to<Schema_d_3_7> | store::assign,
                      encode::value>>
      d_3;
  hosq::Optional<"e",
                 Elem<scan::object | decode::to<Schema_e_4_9> | store::assign,
                      encode::value>>
      e_4;
};

}  // namespace matrix_cases::imp_toml_inline_table_key_dotted_01
