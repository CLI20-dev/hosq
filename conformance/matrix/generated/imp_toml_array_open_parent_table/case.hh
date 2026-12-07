#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_open_parent_table {

using namespace hosq;
namespace t = hosq::types;

struct Schema_parent_table_0_1 {
  hosq::Optional<"arr", t::Array<t::Mapping<t::String, t::Int64>>> arr_0;
  hosq::Optional<"not-arr", t::Int64> not_arr_1;
};

struct Schema {
  hosq::Optional<
      "parent-table",
      Elem<scan::object | decode::to<Schema_parent_table_0_1> | store::assign,
           encode::value>>
      parent_table_0;
};

}  // namespace matrix_cases::imp_toml_array_open_parent_table
