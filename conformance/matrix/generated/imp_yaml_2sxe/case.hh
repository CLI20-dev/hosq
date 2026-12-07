#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_2sxe {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"key", t::String> key_0;
  hosq::Optional<"foo", t::String> foo_1;
};

}  // namespace matrix_cases::imp_yaml_2sxe
