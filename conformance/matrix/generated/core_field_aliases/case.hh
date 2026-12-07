#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_field_aliases {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"id", t::Uint64, t::alias<"i", "uid">> id_0;
  hosq::Optional<"name", t::String, t::alias<"n">> name_1;
};

}  // namespace matrix_cases::core_field_aliases
