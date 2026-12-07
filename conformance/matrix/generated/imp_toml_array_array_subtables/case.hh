#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_array_subtables {

using namespace hosq;
namespace t = hosq::types;

struct Schema_arr_0_Elem_1_subtab_0_2 {
  hosq::Optional<"val", t::Int64> val_0;
};

struct Schema_arr_0_Elem_1 {
  hosq::Optional<"subtab",
                 Elem<scan::object | decode::to<Schema_arr_0_Elem_1_subtab_0_2> |
                          store::assign,
                      encode::value>>
      subtab_0;
};

struct Schema {
  hosq::Optional<"arr",
                 t::Array<Elem<scan::object | decode::to<Schema_arr_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      arr_0;
};

}  // namespace matrix_cases::imp_toml_array_array_subtables
