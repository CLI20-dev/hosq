#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_735y {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E2_2 {
  hosq::Optional<"foo", t::String> foo_0;
};

struct Value_1 {
  t::String e_0;
  t::String e_1;
  Elem<scan::object | decode::to<Value_1_E2_2> | store::assign, encode::value>
      e_2;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_735y
