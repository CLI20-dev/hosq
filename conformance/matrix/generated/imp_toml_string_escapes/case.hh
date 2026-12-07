#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_string_escapes {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"backspace", t::String> backspace_0;
  hosq::Optional<"tab", t::String> tab_1;
  hosq::Optional<"newline", t::String> newline_2;
  hosq::Optional<"formfeed", t::String> formfeed_3;
  hosq::Optional<"carriage", t::String> carriage_4;
  hosq::Optional<"quote", t::String> quote_5;
  hosq::Optional<"backslash", t::String> backslash_6;
  hosq::Optional<"delete", t::String> delete_7;
  hosq::Optional<"unitseparator", t::String> unitseparator_8;
  hosq::Optional<"notunicode1", t::String> notunicode1_9;
  hosq::Optional<"notunicode2", t::String> notunicode2_10;
  hosq::Optional<"notunicode3", t::String> notunicode3_11;
  hosq::Optional<"notunicode4", t::String> notunicode4_12;
};

}  // namespace matrix_cases::imp_toml_string_escapes
