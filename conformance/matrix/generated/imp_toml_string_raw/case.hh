#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_string_raw {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"backspace", t::String> backspace_0;
  hosq::Optional<"tab", t::String> tab_1;
  hosq::Optional<"unescaped_tab", t::String> unescaped_tab_2;
  hosq::Optional<"newline", t::String> newline_3;
  hosq::Optional<"formfeed", t::String> formfeed_4;
  hosq::Optional<"carriage", t::String> carriage_5;
  hosq::Optional<"slash", t::String> slash_6;
  hosq::Optional<"backslash", t::String> backslash_7;
};

}  // namespace matrix_cases::imp_toml_string_raw
