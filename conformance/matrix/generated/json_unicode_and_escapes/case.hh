#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::json_unicode_and_escapes {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"japanese", t::String> japanese_0;
  hosq::Optional<"emoji", t::String> emoji_1;
  hosq::Optional<"escaped", t::String> escaped_2;
  hosq::Optional<"tabs_and_lines", t::String> tabs_and_lines_3;
};

}  // namespace matrix_cases::json_unicode_and_escapes
