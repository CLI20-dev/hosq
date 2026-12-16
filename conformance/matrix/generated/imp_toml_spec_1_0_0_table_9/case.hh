#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_table_9 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_fruit_0_1_apple_0_2_taste_1_3 {
  hosq::Optional<"sweet", t::Bool> sweet_0;
};

struct Schema_fruit_0_1_apple_0_2_texture_2_4 {
  hosq::Optional<"smooth", t::Bool> smooth_0;
};

struct Schema_fruit_0_1_apple_0_2 {
  hosq::Optional<"color", t::String> color_0;
  hosq::Optional<
      "taste", Elem<scan::object | decode::to<Schema_fruit_0_1_apple_0_2_taste_1_3> | store::assign,
                    encode::value>>
      taste_1;
  hosq::Optional<"texture", Elem<scan::object | decode::to<Schema_fruit_0_1_apple_0_2_texture_2_4> |
                                     store::assign,
                                 encode::value>>
      texture_2;
};

struct Schema_fruit_0_1 {
  hosq::Optional<"apple", Elem<scan::object | decode::to<Schema_fruit_0_1_apple_0_2> | store::assign,
                               encode::value>>
      apple_0;
};

struct Schema {
  hosq::Optional<"fruit",
                 Elem<scan::object | decode::to<Schema_fruit_0_1> | store::assign, encode::value>>
      fruit_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_table_9
