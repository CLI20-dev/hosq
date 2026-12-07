#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_string_3 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"str1", t::String> str1_0;
  hosq::Optional<"str2", t::String> str2_1;
  hosq::Optional<"str3", t::String> str3_2;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_string_3
