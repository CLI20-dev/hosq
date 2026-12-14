#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_many {

using namespace hosq;
namespace t = hosq::types;

struct Schema_people_0_Elem_1 {
  hosq::Optional<"first_name", t::String> first_name_0;
  hosq::Optional<"last_name", t::String> last_name_1;
};

struct Schema {
  hosq::Optional<
      "people", t::Array<Elem<scan::object | decode::to<Schema_people_0_Elem_1> |
                                  store::assign,
                              encode::value>>>
      people_0;
};

}  // namespace matrix_cases::imp_toml_table_array_many
