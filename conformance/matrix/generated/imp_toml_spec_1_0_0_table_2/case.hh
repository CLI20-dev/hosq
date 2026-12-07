#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_table_2 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_dog_0_1_tater_man_0_2_type_0_3 {
  hosq::Optional<"name", t::String> name_0;
};

struct Schema_dog_0_1_tater_man_0_2 {
  hosq::Optional<
      "type",
      Elem<scan::object | decode::to<Schema_dog_0_1_tater_man_0_2_type_0_3> |
               store::assign,
           encode::value>>
      type_0;
};

struct Schema_dog_0_1 {
  hosq::Optional<"tater.man",
                 Elem<scan::object | decode::to<Schema_dog_0_1_tater_man_0_2> |
                          store::assign,
                      encode::value>>
      tater_man_0;
};

struct Schema {
  hosq::Optional<"dog",
                 Elem<scan::object | decode::to<Schema_dog_0_1> | store::assign,
                      encode::value>>
      dog_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_table_2
