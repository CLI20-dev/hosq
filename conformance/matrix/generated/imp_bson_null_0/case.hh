#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_null_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Null> a_0;
};

}  // namespace matrix_cases::imp_bson_null_0
