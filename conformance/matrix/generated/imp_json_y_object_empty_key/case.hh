#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_object_empty_key {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"", t::Int64> f__0;
};

}  // namespace matrix_cases::imp_json_y_object_empty_key
