#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_string_quote_comma_01 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"title", t::Array<t::String>> title_0;
};

}  // namespace matrix_cases::imp_toml_array_string_quote_comma_01
