#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_integer_integer {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"answer", t::Int64> answer_0;
  hosq::Optional<"posanswer", t::Int64> posanswer_1;
  hosq::Optional<"neganswer", t::Int64> neganswer_2;
  hosq::Optional<"zero", t::Int64> zero_3;
};

}  // namespace matrix_cases::imp_toml_integer_integer
