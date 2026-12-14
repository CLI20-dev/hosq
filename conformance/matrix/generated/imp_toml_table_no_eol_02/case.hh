#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_no_eol_02 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_table_0_1 {
  hosq::Optional<"a", t::Int64> a_0;
};

struct Schema {
  hosq::Optional<
      "table", Elem<scan::object | decode::to<Schema_table_0_1> | store::assign,
                    encode::value>>
      table_0;
};

}  // namespace matrix_cases::imp_toml_table_no_eol_02
