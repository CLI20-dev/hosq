#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_flat_primitives {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"signed_val", t::Int64> signed_val_1;
  hosq::Optional<"unsigned_val", t::Uint64> unsigned_val_2;
  hosq::Optional<"ratio", t::Float64> ratio_3;
  hosq::Optional<"active", t::Bool> active_4;
};

}  // namespace matrix_cases::core_flat_primitives
