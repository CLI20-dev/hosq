#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::cbor_int_keyed_mapping {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"codes", t::Mapping<t::Int64, t::String>> codes_0;
};

}  // namespace matrix_cases::cbor_int_keyed_mapping
