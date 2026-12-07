#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_float_long {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"longpi", t::Float64> longpi_0;
  hosq::Optional<"neglongpi", t::Float64> neglongpi_1;
};

}  // namespace matrix_cases::imp_toml_float_long
