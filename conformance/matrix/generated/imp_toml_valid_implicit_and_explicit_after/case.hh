#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_valid_implicit_and_explicit_after {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_b_0_2_c_0_3 {
  hosq::Optional<"answer", t::Int64> answer_0;
};

struct Schema_a_0_1_b_0_2 {
  hosq::Optional<"c", Elem<scan::object | decode::to<Schema_a_0_1_b_0_2_c_0_3> |
                               store::assign,
                           encode::value>>
      c_0;
};

struct Schema_a_0_1 {
  hosq::Optional<
      "b", Elem<scan::object | decode::to<Schema_a_0_1_b_0_2> | store::assign,
                encode::value>>
      b_0;
  hosq::Optional<"better", t::Int64> better_1;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_toml_valid_implicit_and_explicit_after
