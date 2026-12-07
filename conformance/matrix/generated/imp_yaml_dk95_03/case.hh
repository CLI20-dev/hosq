#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_dk95_03 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"foo", t::Int64> foo_0;
};

}  // namespace matrix_cases::imp_yaml_dk95_03
