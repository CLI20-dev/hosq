#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_without_super_with_values {

using namespace hosq;
namespace t = hosq::types;

struct Schema_x_0_1_y_0_2_z_0_3_w_0_4 {
  hosq::Optional<"a", t::Int64> a_0;
  hosq::Optional<"b", t::Int64> b_1;
};

struct Schema_x_0_1_y_0_2_z_0_3 {
  hosq::Optional<"w",
                 Elem<scan::object | decode::to<Schema_x_0_1_y_0_2_z_0_3_w_0_4> |
                          store::assign,
                      encode::value>>
      w_0;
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
  hosq::Optional<"c", t::Int64> c_1;
  hosq::Optional<"d", t::Int64> d_2;
};

struct Schema {
  hosq::Optional<"x",
                 Elem<scan::object | decode::to<Schema_x_0_1> | store::assign,
                      encode::value>>
      x_0;
};

}  // namespace matrix_cases::imp_toml_table_without_super_with_values
