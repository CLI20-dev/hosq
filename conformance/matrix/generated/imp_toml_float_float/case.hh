#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_float_float {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"pi", t::Float64> pi_0;
  hosq::Optional<"pospi", t::Float64> pospi_1;
  hosq::Optional<"negpi", t::Float64> negpi_2;
  hosq::Optional<"zero-intpart", t::Float64> zero_intpart_3;
  hosq::Optional<"leading-zero-fractional", t::Float64>
      leading_zero_fractional_4;
};

}  // namespace matrix_cases::imp_toml_float_float
