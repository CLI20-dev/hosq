#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_inline_table_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_name_0_1 {
  hosq::Optional<"first", t::String> first_0;
  hosq::Optional<"last", t::String> last_1;
};

struct Schema_point_1_2 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Schema_animal_2_3_type_0_4 {
  hosq::Optional<"name", t::String> name_0;
};

struct Schema_animal_2_3 {
  hosq::Optional<
      "type",
      Elem<scan::object | decode::to<Schema_animal_2_3_type_0_4> | store::assign,
           encode::value>>
      type_0;
};

struct Schema {
  hosq::Optional<"name",
                 Elem<scan::object | decode::to<Schema_name_0_1> | store::assign,
                      encode::value>>
      name_0;
  hosq::Optional<
      "point", Elem<scan::object | decode::to<Schema_point_1_2> | store::assign,
                    encode::value>>
      point_1;
  hosq::Optional<"animal", Elem<scan::object | decode::to<Schema_animal_2_3> |
                                    store::assign,
                                encode::value>>
      animal_2;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_inline_table_0
