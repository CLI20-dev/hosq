#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_w42u {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E3_2 {
  hosq::Optional<"one", t::String> one_0;
};

struct Value_1 {
  t::Null e_0;
  t::String e_1;
  t::Array<t::String> e_2;
  Elem<scan::object | decode::to<Value_1_E3_2> | store::assign, encode::value>
      e_3;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_w42u
