#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_b6bfbcd1821f {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"ftv", t::Array<t::Float64>> ftv_0;
  hosq::Optional<"tv", t::Array<t::Int64>> tv_1;
  hosq::Optional<"v", t::Array<t::Int64>> v_2;
};

}  // namespace matrix_cases::imp_flexbuffers_b6bfbcd1821f
