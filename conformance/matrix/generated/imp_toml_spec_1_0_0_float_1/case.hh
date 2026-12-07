#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_float_1 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"flt8", t::Float64> flt8_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_float_1
