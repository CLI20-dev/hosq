#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_f3cp {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_E2_2 {
  hosq::Optional<"d", t::Array<t::String>> d_0;
};

struct Schema_a_0_1 {
  t::String e_0;
  t::String e_1;
  Elem<scan::object | decode::to<Schema_a_0_1_E2_2> | store::assign,
       encode::value>
      e_2;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::array | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_yaml_f3cp
