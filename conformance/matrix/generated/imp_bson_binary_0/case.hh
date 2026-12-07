#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_binary_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"x", t::Bytes> x_0;
};

}  // namespace matrix_cases::imp_bson_binary_0
