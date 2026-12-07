#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_float_zero {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"zero", t::Float64> zero_0;
  hosq::Optional<"signed-pos", t::Float64> signed_pos_1;
  hosq::Optional<"signed-neg", t::Float64> signed_neg_2;
  hosq::Optional<"exponent", t::Float64> exponent_3;
  hosq::Optional<"exponent-two-0", t::Float64> exponent_two_0_4;
  hosq::Optional<"exponent-signed-pos", t::Float64> exponent_signed_pos_5;
  hosq::Optional<"exponent-signed-neg", t::Float64> exponent_signed_neg_6;
};

}  // namespace matrix_cases::imp_toml_float_zero
