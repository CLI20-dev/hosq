#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_object_extreme_numbers {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"min", t::Float64> min_0;
  hosq::Optional<"max", t::Float64> max_1;
};

}  // namespace matrix_cases::imp_json_y_object_extreme_numbers
