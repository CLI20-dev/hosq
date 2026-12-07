#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_9sa2 {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E0_2 {
  hosq::Optional<"single line", t::String> single_line_0;
};

struct Value_1_E1_3 {
  hosq::Optional<"multi line", t::String> multi_line_0;
};

struct Value_1 {
  Elem<scan::object | decode::to<Value_1_E0_2> | store::assign, encode::value>
      e_0;
  Elem<scan::object | decode::to<Value_1_E1_3> | store::assign, encode::value>
      e_1;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_9sa2
