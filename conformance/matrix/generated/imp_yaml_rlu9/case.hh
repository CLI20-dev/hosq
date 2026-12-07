#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_rlu9 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"foo", t::Array<t::Int64>> foo_0;
  hosq::Optional<"bar", t::Array<t::Int64>> bar_1;
};

}  // namespace matrix_cases::imp_yaml_rlu9
