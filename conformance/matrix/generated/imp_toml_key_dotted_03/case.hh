#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_dotted_03 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_top_0_1 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_tbl_1_2_a_0_3_b_0_4 {
  hosq::Optional<"c", t::Float64> c_0;
};

struct Schema_tbl_1_2_a_0_3 {
  hosq::Optional<
      "b",
      Elem<scan::object | decode::to<Schema_tbl_1_2_a_0_3_b_0_4> | store::assign,
           encode::value>>
      b_0;
};

struct Schema_tbl_1_2 {
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_tbl_1_2_a_0_3> | store::assign,
                encode::value>>
      a_0;
};

struct Schema_a_2_5_few_0_6_dots_0_7_polka_0_8 {
  hosq::Optional<"dot", t::String> dot_0;
  hosq::Optional<"dance-with", t::String> dance_with_1;
};

struct Schema_a_2_5_few_0_6_dots_0_7 {
  hosq::Optional<
      "polka",
      Elem<scan::object | decode::to<Schema_a_2_5_few_0_6_dots_0_7_polka_0_8> |
               store::assign,
           encode::value>>
      polka_0;
};

struct Schema_a_2_5_few_0_6 {
  hosq::Optional<"dots",
                 Elem<scan::object | decode::to<Schema_a_2_5_few_0_6_dots_0_7> |
                          store::assign,
                      encode::value>>
      dots_0;
};

struct Schema_a_2_5 {
  hosq::Optional<"few", Elem<scan::object | decode::to<Schema_a_2_5_few_0_6> |
                                 store::assign,
                             encode::value>>
      few_0;
};

struct Schema {
  hosq::Optional<"top",
                 Elem<scan::object | decode::to<Schema_top_0_1> | store::assign,
                      encode::value>>
      top_0;
  hosq::Optional<"tbl",
                 Elem<scan::object | decode::to<Schema_tbl_1_2> | store::assign,
                      encode::value>>
      tbl_1;
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_2_5> | store::assign,
                      encode::value>>
      a_2;
};

}  // namespace matrix_cases::imp_toml_key_dotted_03
