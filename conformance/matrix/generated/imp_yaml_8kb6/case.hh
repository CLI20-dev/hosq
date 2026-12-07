#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_8kb6 {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E0_2 {
  hosq::Optional<"single line", t::Null> single_line_0;
  hosq::Optional<"a", t::String> a_1;
};

struct Value_1_E1_3 {
  hosq::Optional<"multi line", t::Null> multi_line_0;
  hosq::Optional<"a", t::String> a_1;
};

struct Value_1 {
  Elem<scan::object | decode::to<Value_1_E0_2> | store::assign, encode::value>
      e_0;
  Elem<scan::object | decode::to<Value_1_E1_3> | store::assign, encode::value>
      e_1;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_8kb6
