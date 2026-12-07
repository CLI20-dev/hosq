#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_integer_literals {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"bin1", t::Int64> bin1_0;
  hosq::Optional<"bin2", t::Int64> bin2_1;
  hosq::Optional<"oct1", t::Int64> oct1_2;
  hosq::Optional<"oct2", t::Int64> oct2_3;
  hosq::Optional<"oct3", t::Int64> oct3_4;
  hosq::Optional<"hex1", t::Int64> hex1_5;
  hosq::Optional<"hex2", t::Int64> hex2_6;
  hosq::Optional<"hex3", t::Int64> hex3_7;
  hosq::Optional<"hex4", t::Int64> hex4_8;
};

}  // namespace matrix_cases::imp_toml_integer_literals
