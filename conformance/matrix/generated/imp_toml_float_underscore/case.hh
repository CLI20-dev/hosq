#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_float_underscore {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"before", t::Float64> before_0;
  hosq::Optional<"after", t::Float64> after_1;
  hosq::Optional<"exponent", t::Float64> exponent_2;
};

}  // namespace matrix_cases::imp_toml_float_underscore
