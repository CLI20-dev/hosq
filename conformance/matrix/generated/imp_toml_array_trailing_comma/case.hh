#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_trailing_comma {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"arr-1", t::Array<t::Int64>> arr_1_0;
  hosq::Optional<"arr-2", t::Array<t::Int64>> arr_2_1;
  hosq::Optional<"arr-3", t::Array<t::Int64>> arr_3_2;
  hosq::Optional<"arr-4", t::Array<t::Int64>> arr_4_3;
};

}  // namespace matrix_cases::imp_toml_array_trailing_comma
