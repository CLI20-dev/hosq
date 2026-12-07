#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_sub_empty {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1 {
  hosq::Optional<"b", t::Mapping<t::String, t::Int64>> b_0;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_toml_table_sub_empty
