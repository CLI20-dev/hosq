#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_bool {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Array<t::Bool>> a_0;
};

}  // namespace matrix_cases::imp_toml_array_bool
