#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_8qbe {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"key", t::Array<t::String>> key_0;
};

}  // namespace matrix_cases::imp_yaml_8qbe
