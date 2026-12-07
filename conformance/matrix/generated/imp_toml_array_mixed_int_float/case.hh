#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_mixed_int_float {

using namespace hosq;
namespace t = hosq::types;

struct Schema_ints_and_floats_0_1 {
  t::Int64 e_0;
  t::Float64 e_1;
};

struct Schema {
  hosq::Optional<
      "ints-and-floats",
      Elem<scan::array | decode::to<Schema_ints_and_floats_0_1> | store::assign,
           encode::value>>
      ints_and_floats_0;
};

}  // namespace matrix_cases::imp_toml_array_mixed_int_float
