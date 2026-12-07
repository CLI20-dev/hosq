#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_empty_containers {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"empty_str", t::String> empty_str_0;
  hosq::Optional<"empty_ints", t::Array<t::Int64>> empty_ints_1;
  hosq::Optional<"empty_map", t::Mapping<t::String, t::Int64>> empty_map_2;
};

}  // namespace matrix_cases::core_empty_containers
