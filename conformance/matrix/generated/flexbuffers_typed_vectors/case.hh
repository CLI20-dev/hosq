#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::flexbuffers_typed_vectors {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"ints", t::Array<t::Int64>> ints_0;
  hosq::Optional<"floats", t::Array<t::Float64>> floats_1;
  hosq::Optional<"bools", t::Array<t::Bool>> bools_2;
  hosq::Optional<"strings", t::Array<t::String>> strings_3;
};

}  // namespace matrix_cases::flexbuffers_typed_vectors
