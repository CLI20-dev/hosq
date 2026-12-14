#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_mixed_int_string {

using namespace hosq;
namespace t = hosq::types;

struct Schema_strings_and_ints_0_1 {
  t::String e_0;
  t::Int64 e_1;
};

struct Schema {
  hosq::Optional<
      "strings-and-ints",
      Elem<scan::array | decode::to<Schema_strings_and_ints_0_1> | store::assign,
           encode::value>>
      strings_and_ints_0;
};

}  // namespace matrix_cases::imp_toml_array_mixed_int_string
