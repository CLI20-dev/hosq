#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_j7pz {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E0_2 {
  hosq::Optional<"Mark McGwire", t::Int64> Mark_McGwire_0;
};

struct Value_1_E1_3 {
  hosq::Optional<"Sammy Sosa", t::Int64> Sammy_Sosa_0;
};

struct Value_1_E2_4 {
  hosq::Optional<"Ken Griffy", t::Int64> Ken_Griffy_0;
};

struct Value_1 {
  Elem<scan::object | decode::to<Value_1_E0_2> | store::assign, encode::value>
      e_0;
  Elem<scan::object | decode::to<Value_1_E1_3> | store::assign, encode::value>
      e_1;
  Elem<scan::object | decode::to<Value_1_E2_4> | store::assign, encode::value>
      e_2;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_j7pz
