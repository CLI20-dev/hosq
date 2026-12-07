#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_7bub {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"hr", t::Array<t::String>> hr_0;
  hosq::Optional<"rbi", t::Array<t::String>> rbi_1;
};

}  // namespace matrix_cases::imp_yaml_7bub
