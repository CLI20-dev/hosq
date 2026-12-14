#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_dotted_02 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_count_0_1 {
  hosq::Optional<"a", t::Int64> a_0;
  hosq::Optional<"b", t::Int64> b_1;
  hosq::Optional<"c", t::Int64> c_2;
  hosq::Optional<"d", t::Int64> d_3;
  hosq::Optional<"e", t::Int64> e_4;
  hosq::Optional<"f", t::Int64> f_5;
  hosq::Optional<"g", t::Int64> g_6;
  hosq::Optional<"h", t::Int64> h_7;
  hosq::Optional<"i", t::Int64> i_8;
  hosq::Optional<"j", t::Int64> j_9;
  hosq::Optional<"k", t::Int64> k_10;
  hosq::Optional<"l", t::Int64> l_11;
};

struct Schema {
  hosq::Optional<
      "count", Elem<scan::object | decode::to<Schema_count_0_1> | store::assign,
                    encode::value>>
      count_0;
};

}  // namespace matrix_cases::imp_toml_key_dotted_02
