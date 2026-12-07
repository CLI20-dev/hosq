#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_string_multiline {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"equivalent_one", t::String> equivalent_one_0;
  hosq::Optional<"equivalent_two", t::String> equivalent_two_1;
  hosq::Optional<"equivalent_three", t::String> equivalent_three_2;
  hosq::Optional<"whitespace-after-bs", t::String> whitespace_after_bs_3;
  hosq::Optional<"no-space", t::String> no_space_4;
  hosq::Optional<"keep-ws-before", t::String> keep_ws_before_5;
  hosq::Optional<"escape-bs-1", t::String> escape_bs_1_6;
  hosq::Optional<"escape-bs-2", t::String> escape_bs_2_7;
  hosq::Optional<"escape-bs-3", t::String> escape_bs_3_8;
};

}  // namespace matrix_cases::imp_toml_string_multiline
