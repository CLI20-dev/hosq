#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_object_simple {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Array<t::Int64>> a_0;
};

}  // namespace matrix_cases::imp_json_y_object_simple
