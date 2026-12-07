#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_binary_13 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_x_0_1 {
  hosq::Optional<"$type", t::Int64> _type_0;
};

struct Schema {
  hosq::Optional<"x",
                 Elem<scan::object | decode::to<Schema_x_0_1> | store::assign,
                      encode::value>>
      x_0;
};

}  // namespace matrix_cases::imp_bson_binary_13
