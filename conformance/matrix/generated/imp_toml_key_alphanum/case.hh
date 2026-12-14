#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_alphanum {

using namespace hosq;
namespace t = hosq::types;

struct Schema_f_2018_10_8_1 {
  hosq::Optional<"001", t::Int64> f_001_0;
};

struct Schema_a_a_a_9_2 {
  hosq::Optional<"_", t::Bool> __0;
};

struct Schema {
  hosq::Optional<"alpha", t::String> alpha_0;
  hosq::Optional<"123", t::String> f_123_1;
  hosq::Optional<"000111", t::String> f_000111_2;
  hosq::Optional<"10e3", t::String> f_10e3_3;
  hosq::Optional<"one1two2", t::String> one1two2_4;
  hosq::Optional<"with-dash", t::String> with_dash_5;
  hosq::Optional<"under_score", t::String> under_score_6;
  hosq::Optional<"34-11", t::Int64> f_34_11_7;
  hosq::Optional<
      "2018_10",
      Elem<scan::object | decode::to<Schema_f_2018_10_8_1> | store::assign,
           encode::value>>
      f_2018_10_8;
  hosq::Optional<
      "a-a-a", Elem<scan::object | decode::to<Schema_a_a_a_9_2> | store::assign,
                    encode::value>>
      a_a_a_9;
};

}  // namespace matrix_cases::imp_toml_key_alphanum
