#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_numeric_08 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"1", t::String> f_1_0;
  hosq::Optional<"01", t::String> f_01_1;
};

}  // namespace matrix_cases::imp_toml_key_numeric_08
