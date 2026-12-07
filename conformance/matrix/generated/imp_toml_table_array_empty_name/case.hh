#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_empty_name {

using namespace hosq;
namespace t = hosq::types;

struct Schema_f__0_Elem_1 {
  hosq::Optional<"a", t::Int64> a_0;
};

struct Schema {
  hosq::Optional<
      "", t::Array<
              Elem<scan::object | decode::to<Schema_f__0_Elem_1> | store::assign,
                   encode::value>>>
      f__0;
};

}  // namespace matrix_cases::imp_toml_table_array_empty_name
