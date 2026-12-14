#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_mixed_int_array {

using namespace hosq;
namespace t = hosq::types;

struct Schema_arrays_and_ints_0_1 {
  t::Int64 e_0;
  t::Array<t::String> e_1;
};

struct Schema {
  hosq::Optional<
      "arrays-and-ints",
      Elem<scan::array | decode::to<Schema_arrays_and_ints_0_1> | store::assign,
           encode::value>>
      arrays_and_ints_0;
};

}  // namespace matrix_cases::imp_toml_array_mixed_int_array
