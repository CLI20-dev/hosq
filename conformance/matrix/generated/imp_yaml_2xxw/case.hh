#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_2xxw {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"Mark McGwire", t::Null> Mark_McGwire_0;
  hosq::Optional<"Sammy Sosa", t::Null> Sammy_Sosa_1;
  hosq::Optional<"Ken Griff", t::Null> Ken_Griff_2;
};

}  // namespace matrix_cases::imp_yaml_2xxw
