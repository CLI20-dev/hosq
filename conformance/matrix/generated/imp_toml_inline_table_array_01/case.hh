#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_array_01 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_arr_0_Elem_1 {
  hosq::Optional<"a", t::Int64> a_0;
};

struct Schema_people_1_Elem_2 {
  hosq::Optional<"first_name", t::String> first_name_0;
  hosq::Optional<"last_name", t::String> last_name_1;
};

struct Schema {
  hosq::Optional<"arr",
                 t::Array<Elem<scan::object | decode::to<Schema_arr_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      arr_0;
  hosq::Optional<
      "people", t::Array<Elem<scan::object | decode::to<Schema_people_1_Elem_2> |
                                  store::assign,
                              encode::value>>>
      people_1;
};

}  // namespace matrix_cases::imp_toml_inline_table_array_01
