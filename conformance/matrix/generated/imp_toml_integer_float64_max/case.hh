#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_integer_float64_max {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"max_int", t::Int64> max_int_0;
  hosq::Optional<"min_int", t::Int64> min_int_1;
};

}  // namespace matrix_cases::imp_toml_integer_float64_max
