#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_lp6e {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E1_2 {
  hosq::Optional<"a", t::String> a_0;
  hosq::Optional<"c", t::String> c_1;
  hosq::Optional<"e", t::String> e_2;
};

struct Value_1 {
  t::Array<t::String> e_0;
  Elem<scan::object | decode::to<Value_1_E1_2> | store::assign, encode::value>
      e_1;
  t::Array<t::Int64> e_2;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_lp6e
