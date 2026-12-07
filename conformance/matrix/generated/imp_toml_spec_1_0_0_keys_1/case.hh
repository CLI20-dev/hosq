#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_keys_1 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"127.0.0.1", t::String> f_127_0_0_1_0;
  hosq::Optional<"character encoding", t::String> character_encoding_1;
  hosq::Optional<"\312\216\307\235\312\236", t::String> ____2;
  hosq::Optional<"key2", t::String> key2_3;
  hosq::Optional<"quoted \"value\"", t::String> quoted__value__4;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_keys_1
