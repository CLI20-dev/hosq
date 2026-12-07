#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_652z {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"?foo", t::String> _foo_0;
  hosq::Optional<"bar", t::Int64> bar_1;
};

}  // namespace matrix_cases::imp_yaml_652z
