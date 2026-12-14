#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_array_of_tables_1 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_fruits_0_1_E0_2_physical_1_3 {
  hosq::Optional<"color", t::String> color_0;
  hosq::Optional<"shape", t::String> shape_1;
};

struct Schema_fruits_0_1_E0_2_varieties_2_Elem_4 {
  hosq::Optional<"name", t::String> name_0;
};

struct Schema_fruits_0_1_E0_2 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<
      "physical",
      Elem<scan::object | decode::to<Schema_fruits_0_1_E0_2_physical_1_3> |
               store::assign,
           encode::value>>
      physical_1;
  hosq::Optional<
      "varieties",
      t::Array<Elem<scan::object |
                        decode::to<Schema_fruits_0_1_E0_2_varieties_2_Elem_4> |
                        store::assign,
                    encode::value>>>
      varieties_2;
};

struct Schema_fruits_0_1_E1_5_varieties_1_Elem_6 {
  hosq::Optional<"name", t::String> name_0;
};

struct Schema_fruits_0_1_E1_5 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<
      "varieties",
      t::Array<Elem<scan::object |
                        decode::to<Schema_fruits_0_1_E1_5_varieties_1_Elem_6> |
                        store::assign,
                    encode::value>>>
      varieties_1;
};

struct Schema_fruits_0_1 {
  Elem<scan::object | decode::to<Schema_fruits_0_1_E0_2> | store::assign,
       encode::value>
      e_0;
  Elem<scan::object | decode::to<Schema_fruits_0_1_E1_5> | store::assign,
       encode::value>
      e_1;
};

struct Schema {
  hosq::Optional<
      "fruits", Elem<scan::array | decode::to<Schema_fruits_0_1> | store::assign,
                     encode::value>>
      fruits_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_array_of_tables_1
