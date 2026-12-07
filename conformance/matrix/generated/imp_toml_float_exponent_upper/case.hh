#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_float_exponent_upper {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"exp", t::Float64> exp_0;
  hosq::Optional<"pos-exp", t::Float64> pos_exp_1;
  hosq::Optional<"neg-exp", t::Float64> neg_exp_2;
  hosq::Optional<"zero-exp", t::Float64> zero_exp_3;
  hosq::Optional<"frac", t::Float64> frac_4;
  hosq::Optional<"neg", t::Float64> neg_5;
  hosq::Optional<"zero", t::Float64> zero_6;
  hosq::Optional<"zero-plus", t::Float64> zero_plus_7;
};

}  // namespace matrix_cases::imp_toml_float_exponent_upper
