#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_q88a {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E1_2 {
  hosq::Optional<"a", t::String> a_0;
};

struct Value_1 {
  t::Array<t::String> e_0;
  Elem<scan::object | decode::to<Value_1_E1_2> | store::assign, encode::value>
      e_1;
  t::String e_2;
  t::String e_3;
  t::String e_4;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_q88a
