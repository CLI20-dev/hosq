#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_table_4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_x_0_1_y_0_2_z_0_3 {
  hosq::Optional<"w", t::Mapping<t::String, t::Int64>> w_0;
};

struct Schema_x_0_1_y_0_2 {
  hosq::Optional<"z", Elem<scan::object | decode::to<Schema_x_0_1_y_0_2_z_0_3> |
                               store::assign,
                           encode::value>>
      z_0;
};

struct Schema_x_0_1 {
  hosq::Optional<
      "y", Elem<scan::object | decode::to<Schema_x_0_1_y_0_2> | store::assign,
                encode::value>>
      y_0;
};

struct Schema {
  hosq::Optional<"x",
                 Elem<scan::object | decode::to<Schema_x_0_1> | store::assign,
                      encode::value>>
      x_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_table_4
