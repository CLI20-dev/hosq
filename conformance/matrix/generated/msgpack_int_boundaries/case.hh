#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::msgpack_int_boundaries {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"values", t::Array<t::Int64>> values_0;
};

}  // namespace matrix_cases::msgpack_int_boundaries
