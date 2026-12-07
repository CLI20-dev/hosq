#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_int64_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Int64> a_0;
};

}  // namespace matrix_cases::imp_bson_int64_0
