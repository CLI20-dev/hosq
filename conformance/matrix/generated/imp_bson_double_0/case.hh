#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_double_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"d", t::Float64> d_0;
};

}  // namespace matrix_cases::imp_bson_double_0
