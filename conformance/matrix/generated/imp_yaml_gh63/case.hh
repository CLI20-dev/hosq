#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_gh63 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Float64> a_0;
  hosq::Optional<"fifteen", t::String> fifteen_1;
};

}  // namespace matrix_cases::imp_yaml_gh63
