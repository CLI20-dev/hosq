#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_yd5x {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E1_2 {
  t::String e_0;
  t::Int64 e_1;
  t::Float64 e_2;
};

struct Value_1_E2_3 {
  t::String e_0;
  t::Int64 e_1;
  t::Float64 e_2;
};

struct Value_1 {
  t::Array<t::String> e_0;
  Elem<scan::array | decode::to<Value_1_E1_2> | store::assign, encode::value>
      e_1;
  Elem<scan::array | decode::to<Value_1_E2_3> | store::assign, encode::value>
      e_2;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_yd5x
