#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_names {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_b_0_2 {
  hosq::Optional<"c", t::Mapping<t::String, t::Int64>> c_0;
};

struct Schema_a_0_1 {
  hosq::Optional<
      "b", Elem<scan::object | decode::to<Schema_a_0_1_b_0_2> | store::assign,
                encode::value>>
      b_0;
  hosq::Optional<"b.c", t::Mapping<t::String, t::Int64>> b_c_1;
  hosq::Optional<"d.e", t::Mapping<t::String, t::Int64>> d_e_2;
  hosq::Optional<" x ", t::Mapping<t::String, t::Int64>> _x__3;
};

struct Schema_d_1_3_e_0_4 {
  hosq::Optional<"f", t::Mapping<t::String, t::Int64>> f_0;
};

struct Schema_d_1_3 {
  hosq::Optional<
      "e", Elem<scan::object | decode::to<Schema_d_1_3_e_0_4> | store::assign,
                encode::value>>
      e_0;
};

struct Schema_g_2_5_h_0_6 {
  hosq::Optional<"i", t::Mapping<t::String, t::Int64>> i_0;
};

struct Schema_g_2_5 {
  hosq::Optional<
      "h", Elem<scan::object | decode::to<Schema_g_2_5_h_0_6> | store::assign,
                encode::value>>
      h_0;
};

struct Schema_j_3_7___0_8 {
  hosq::Optional<"l", t::Mapping<t::String, t::Int64>> l_0;
};

struct Schema_j_3_7 {
  hosq::Optional<"\312\236", Elem<scan::object | decode::to<Schema_j_3_7___0_8> |
                                      store::assign,
                                  encode::value>>
      __0;
};

struct Schema_x_4_9_f_1_0_10 {
  hosq::Optional<"2", t::Mapping<t::String, t::Int64>> f_2_0;
};

struct Schema_x_4_9 {
  hosq::Optional<
      "1", Elem<scan::object | decode::to<Schema_x_4_9_f_1_0_10> | store::assign,
                encode::value>>
      f_1_0;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
  hosq::Optional<"d",
                 Elem<scan::object | decode::to<Schema_d_1_3> | store::assign,
                      encode::value>>
      d_1;
  hosq::Optional<"g",
                 Elem<scan::object | decode::to<Schema_g_2_5> | store::assign,
                      encode::value>>
      g_2;
  hosq::Optional<"j",
                 Elem<scan::object | decode::to<Schema_j_3_7> | store::assign,
                      encode::value>>
      j_3;
  hosq::Optional<"x",
                 Elem<scan::object | decode::to<Schema_x_4_9> | store::assign,
                      encode::value>>
      x_4;
};

}  // namespace matrix_cases::imp_toml_table_names
