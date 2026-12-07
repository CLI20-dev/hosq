#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_within_dotted {

using namespace hosq;
namespace t = hosq::types;

struct Schema_fruit_0_1_apple_0_2_seeds_1_Elem_3 {
  hosq::Optional<"size", t::Int64> size_0;
};

struct Schema_fruit_0_1_apple_0_2 {
  hosq::Optional<"color", t::String> color_0;
  hosq::Optional<
      "seeds",
      t::Array<Elem<scan::object |
                        decode::to<Schema_fruit_0_1_apple_0_2_seeds_1_Elem_3> |
                        store::assign,
                    encode::value>>>
      seeds_1;
};

struct Schema_fruit_0_1 {
  hosq::Optional<
      "apple",
      Elem<scan::object | decode::to<Schema_fruit_0_1_apple_0_2> | store::assign,
           encode::value>>
      apple_0;
};

struct Schema {
  hosq::Optional<
      "fruit", Elem<scan::object | decode::to<Schema_fruit_0_1> | store::assign,
                    encode::value>>
      fruit_0;
};

}  // namespace matrix_cases::imp_toml_table_array_within_dotted
