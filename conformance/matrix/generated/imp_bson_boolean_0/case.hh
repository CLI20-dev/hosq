#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_boolean_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"b", t::Bool> b_0;
};

}  // namespace matrix_cases::imp_bson_boolean_0
