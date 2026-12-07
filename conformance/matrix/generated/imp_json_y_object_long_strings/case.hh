#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_object_long_strings {

using namespace hosq;
namespace t = hosq::types;

struct Schema_x_0_Elem_1 {
  hosq::Optional<"id", t::String> id_0;
};

struct Schema {
  hosq::Optional<
      "x",
      t::Array<Elem<scan::object | decode::to<Schema_x_0_Elem_1> | store::assign,
                    encode::value>>>
      x_0;
  hosq::Optional<"id", t::String> id_1;
};

}  // namespace matrix_cases::imp_json_y_object_long_strings
