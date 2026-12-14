#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_empty {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"thevoid",
                 t::Array<t::Array<t::Array<t::Array<t::Array<t::Int64>>>>>>
      thevoid_0;
};

}  // namespace matrix_cases::imp_toml_array_empty
