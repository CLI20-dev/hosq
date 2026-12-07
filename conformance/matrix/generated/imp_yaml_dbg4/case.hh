#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_dbg4 {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E5_2 {
  t::String e_0;
  t::String e_1;
  t::String e_2;
  t::Int64 e_3;
  t::String e_4;
};

struct Value_1 {
  t::String e_0;
  t::String e_1;
  t::String e_2;
  t::Int64 e_3;
  t::String e_4;
  Elem<scan::array | decode::to<Value_1_E5_2> | store::assign, encode::value>
      e_5;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_dbg4
