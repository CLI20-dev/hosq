#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_g4rs {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"unicode", t::String> unicode_0;
  hosq::Optional<"control", t::String> control_1;
  hosq::Optional<"hex esc", t::String> hex_esc_2;
  hosq::Optional<"single", t::String> single_3;
  hosq::Optional<"quoted", t::String> quoted_4;
  hosq::Optional<"tie-fighter", t::String> tie_fighter_5;
};

}  // namespace matrix_cases::imp_yaml_g4rs
