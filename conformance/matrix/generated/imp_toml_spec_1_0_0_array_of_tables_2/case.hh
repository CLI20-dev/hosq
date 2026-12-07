#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_array_of_tables_2 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_points_0_Elem_1 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
  hosq::Optional<"z", t::Int64> z_2;
};

struct Schema {
  hosq::Optional<
      "points", t::Array<Elem<scan::object | decode::to<Schema_points_0_Elem_1> |
                                  store::assign,
                              encode::value>>>
      points_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_array_of_tables_2
