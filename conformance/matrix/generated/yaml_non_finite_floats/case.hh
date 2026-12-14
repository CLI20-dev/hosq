#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::yaml_non_finite_floats {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"pos_inf", t::Float64> pos_inf_0;
  hosq::Optional<"neg_inf", t::Float64> neg_inf_1;
  hosq::Optional<"finite", t::Float64> finite_2;
};

}  // namespace matrix_cases::yaml_non_finite_floats
