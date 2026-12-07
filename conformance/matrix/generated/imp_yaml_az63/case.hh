#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_az63 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"one", t::Array<t::Int64>> one_0;
  hosq::Optional<"four", t::Int64> four_1;
};

}  // namespace matrix_cases::imp_yaml_az63
