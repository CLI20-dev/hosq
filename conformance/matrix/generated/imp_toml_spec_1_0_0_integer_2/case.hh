#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_integer_2 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"hex1", t::Int64> hex1_0;
  hosq::Optional<"hex2", t::Int64> hex2_1;
  hosq::Optional<"hex3", t::Int64> hex3_2;
  hosq::Optional<"oct1", t::Int64> oct1_3;
  hosq::Optional<"oct2", t::Int64> oct2_4;
  hosq::Optional<"bin1", t::Int64> bin1_5;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_integer_2
