#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_table_array_string_backslash {

using namespace hosq;
namespace t = hosq::types;

struct Schema_foo_0_Elem_1 {
  hosq::Optional<"bar", t::String> bar_0;
};

struct Schema {
  hosq::Optional<"foo",
                 t::Array<Elem<scan::object | decode::to<Schema_foo_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      foo_0;
};

}  // namespace matrix_cases::imp_toml_array_table_array_string_backslash
