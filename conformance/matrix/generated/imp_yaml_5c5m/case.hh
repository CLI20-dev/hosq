#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_5c5m {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E0_2 {
  hosq::Optional<"one", t::String> one_0;
  hosq::Optional<"three", t::String> three_1;
};

struct Value_1_E1_3 {
  hosq::Optional<"five", t::String> five_0;
  hosq::Optional<"seven", t::String> seven_1;
};

struct Value_1 {
  Elem<scan::object | decode::to<Value_1_E0_2> | store::assign, encode::value>
      e_0;
  Elem<scan::object | decode::to<Value_1_E1_3> | store::assign, encode::value>
      e_1;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_5c5m
