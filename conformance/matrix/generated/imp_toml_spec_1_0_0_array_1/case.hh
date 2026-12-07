#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_array_1 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"integers2", t::Array<t::Int64>> integers2_0;
  hosq::Optional<"integers3", t::Array<t::Int64>> integers3_1;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_array_1
