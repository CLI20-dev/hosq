#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_zf4x {

using namespace hosq;
namespace t = hosq::types;

struct Schema_Mark_McGwire_0_1 {
  hosq::Optional<"hr", t::Int64> hr_0;
  hosq::Optional<"avg", t::Float64> avg_1;
};

struct Schema_Sammy_Sosa_1_2 {
  hosq::Optional<"hr", t::Int64> hr_0;
  hosq::Optional<"avg", t::Float64> avg_1;
};

struct Schema {
  hosq::Optional<
      "Mark McGwire",
      Elem<scan::object | decode::to<Schema_Mark_McGwire_0_1> | store::assign, encode::value>>
      Mark_McGwire_0;
  hosq::Optional<"Sammy Sosa", Elem<scan::object | decode::to<Schema_Sammy_Sosa_1_2> | store::assign,
                                    encode::value>>
      Sammy_Sosa_1;
};

}  // namespace matrix_cases::imp_yaml_zf4x
