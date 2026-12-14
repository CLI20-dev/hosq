#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_special_word {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"false", t::Bool> false_0;
  hosq::Optional<"true", t::Int64> true_1;
  hosq::Optional<"inf", t::Int64> inf_2;
  hosq::Optional<"nan", t::String> nan_3;
};

}  // namespace matrix_cases::imp_toml_key_special_word
