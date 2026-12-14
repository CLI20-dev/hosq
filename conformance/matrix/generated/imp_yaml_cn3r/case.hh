#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_cn3r {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E0_2 {
  hosq::Optional<"a", t::String> a_0;
};

struct Value_1_E1_3 {
  hosq::Optional<"c", t::String> c_0;
};

struct Value_1_E2_4 {
  hosq::Optional<"e", t::String> e_0;
};

struct Value_1_E3_5 {
  hosq::Optional<"g", t::String> g_0;
};

struct Value_1 {
  Elem<scan::object | decode::to<Value_1_E0_2> | store::assign, encode::value>
      e_0;
  Elem<scan::object | decode::to<Value_1_E1_3> | store::assign, encode::value>
      e_1;
  Elem<scan::object | decode::to<Value_1_E2_4> | store::assign, encode::value>
      e_2;
  Elem<scan::object | decode::to<Value_1_E3_5> | store::assign, encode::value>
      e_3;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_cn3r
