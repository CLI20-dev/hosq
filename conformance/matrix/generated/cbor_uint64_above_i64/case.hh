#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::cbor_uint64_above_i64 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"max_u64", t::Uint64> max_u64_0;
  hosq::Optional<"above_i64", t::Uint64> above_i64_1;
  hosq::Optional<"zero", t::Uint64> zero_2;
};

}  // namespace matrix_cases::cbor_uint64_above_i64
