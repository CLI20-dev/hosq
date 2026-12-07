#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_8udb {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E4_2 {
  hosq::Optional<"single", t::String> single_0;
};

struct Value_1 {
  t::String e_0;
  t::String e_1;
  t::String e_2;
  t::Array<t::String> e_3;
  Elem<scan::object | decode::to<Value_1_E4_2> | store::assign, encode::value>
      e_4;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_8udb
