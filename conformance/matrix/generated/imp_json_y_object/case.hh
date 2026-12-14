#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_object {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"asd", t::String> asd_0;
  hosq::Optional<"dfg", t::String> dfg_1;
};

}  // namespace matrix_cases::imp_json_y_object
