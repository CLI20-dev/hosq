#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_jr7v {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E2_2 {
  hosq::Optional<"key", t::String> key_0;
};

struct Value_1_E5_3 {
  hosq::Optional<"key", t::String> key_0;
};

struct Value_1_E6_4 {
  hosq::Optional<"key", t::String> key_0;
};

struct Value_1_E7_5 {
  hosq::Optional<"key?", t::String> key__0;
};

struct Value_1 {
  t::String e_0;
  t::String e_1;
  Elem<scan::object | decode::to<Value_1_E2_2> | store::assign, encode::value>
      e_2;
  t::Array<t::String> e_3;
  t::Array<t::String> e_4;
  Elem<scan::object | decode::to<Value_1_E5_3> | store::assign, encode::value>
      e_5;
  Elem<scan::object | decode::to<Value_1_E6_4> | store::assign, encode::value>
      e_6;
  Elem<scan::object | decode::to<Value_1_E7_5> | store::assign, encode::value>
      e_7;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_jr7v
