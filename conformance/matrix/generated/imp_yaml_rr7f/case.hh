#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_rr7f {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"d", t::Int64> d_0;
  hosq::Optional<"a", t::Float64> a_1;
};

}  // namespace matrix_cases::imp_yaml_rr7f
