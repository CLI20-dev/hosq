#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_string_escape_tricky {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"end_esc", t::String> end_esc_0;
  hosq::Optional<"lit_end_esc", t::String> lit_end_esc_1;
  hosq::Optional<"multiline_unicode", t::String> multiline_unicode_2;
  hosq::Optional<"multiline_not_unicode", t::String> multiline_not_unicode_3;
  hosq::Optional<"multiline_end_esc", t::String> multiline_end_esc_4;
  hosq::Optional<"lit_multiline_not_unicode", t::String>
      lit_multiline_not_unicode_5;
  hosq::Optional<"lit_multiline_end", t::String> lit_multiline_end_6;
};

}  // namespace matrix_cases::imp_toml_string_escape_tricky
