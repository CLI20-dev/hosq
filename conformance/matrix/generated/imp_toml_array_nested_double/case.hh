#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_nested_double {

using namespace hosq;
namespace t = hosq::types;

struct Schema_nest_0_Elem_1_E1_2 {
  t::Int64 e_0;
  t::Int64 e_1;
  t::Array<t::Int64> e_2;
};

struct Schema_nest_0_Elem_1 {
  t::Array<t::String> e_0;
  Elem<scan::array | decode::to<Schema_nest_0_Elem_1_E1_2> | store::assign,
       encode::value>
      e_1;
};

struct Schema {
  hosq::Optional<"nest",
                 t::Array<Elem<scan::array | decode::to<Schema_nest_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      nest_0;
};

}  // namespace matrix_cases::imp_toml_array_nested_double
