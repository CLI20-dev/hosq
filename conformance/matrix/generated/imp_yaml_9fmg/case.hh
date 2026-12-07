#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_9fmg {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_b_0_2 {
  hosq::Optional<"c", t::String> c_0;
};

struct Schema_a_0_1_e_1_3 {
  hosq::Optional<"f", t::String> f_0;
};

struct Schema_a_0_1 {
  hosq::Optional<
      "b", Elem<scan::object | decode::to<Schema_a_0_1_b_0_2> | store::assign,
                encode::value>>
      b_0;
  hosq::Optional<
      "e", Elem<scan::object | decode::to<Schema_a_0_1_e_1_3> | store::assign,
                encode::value>>
      e_1;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
  hosq::Optional<"h", t::String> h_1;
};

}  // namespace matrix_cases::imp_yaml_9fmg
