#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_keys_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"key", t::String> key_0;
  hosq::Optional<"bare_key", t::String> bare_key_1;
  hosq::Optional<"bare-key", t::String> bare_key_2;
  hosq::Optional<"1234", t::String> f_1234_3;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_keys_0
