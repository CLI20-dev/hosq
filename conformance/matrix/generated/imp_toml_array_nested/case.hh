#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_nested {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"nest", t::Array<t::Array<t::String>>> nest_0;
};

}  // namespace matrix_cases::imp_toml_array_nested
