#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_escapes {

using namespace hosq;
namespace t = hosq::types;

struct Schema__quoted__5_1 {
  hosq::Optional<"quote", t::Bool> quote_0;
};

struct Schema_a_b_6_2 {
  hosq::Optional<"\303\200", t::Mapping<t::String, t::Int64>> __0;
};

struct Schema {
  hosq::Optional<"\n", t::String> __0;
  hosq::Optional<"\010", t::String> __1;
  hosq::Optional<"\303\200", t::String> __2;
  hosq::Optional<"\"", t::String> __3;
  hosq::Optional<"backsp\010\010", t::Mapping<t::String, t::Int64>> backsp___4;
  hosq::Optional<
      "\"quoted\"",
      Elem<scan::object | decode::to<Schema__quoted__5_1> | store::assign,
           encode::value>>
      _quoted__5;
  hosq::Optional<"a.b",
                 Elem<scan::object | decode::to<Schema_a_b_6_2> | store::assign,
                      encode::value>>
      a_b_6;
};

}  // namespace matrix_cases::imp_toml_key_escapes
