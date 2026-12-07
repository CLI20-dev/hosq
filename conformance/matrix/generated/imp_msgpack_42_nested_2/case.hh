#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_msgpack_42_nested_2 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Mapping<t::String, t::Int64>> a_0;
};

}  // namespace matrix_cases::imp_msgpack_42_nested_2
