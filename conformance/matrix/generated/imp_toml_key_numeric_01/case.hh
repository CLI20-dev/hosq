#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_numeric_01 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"1", t::Bool> f_1_0;
};

}  // namespace matrix_cases::imp_toml_key_numeric_01
