#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_cbor_vec_68 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Int64> a_0;
  hosq::Optional<"b", t::Array<t::Int64>> b_1;
};

}  // namespace matrix_cases::imp_cbor_vec_68
