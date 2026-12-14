#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_bool {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1 {
  hosq::Optional<"a", t::Bool> a_0;
  hosq::Optional<"b", t::Bool> b_1;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_toml_inline_table_bool
