#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_table_1 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_table_1_0_1 {
  hosq::Optional<"key1", t::String> key1_0;
  hosq::Optional<"key2", t::Int64> key2_1;
};

struct Schema_table_2_1_2 {
  hosq::Optional<"key1", t::String> key1_0;
  hosq::Optional<"key2", t::Int64> key2_1;
};

struct Schema {
  hosq::Optional<"table-1", Elem<scan::object | decode::to<Schema_table_1_0_1> |
                                     store::assign,
                                 encode::value>>
      table_1_0;
  hosq::Optional<"table-2", Elem<scan::object | decode::to<Schema_table_2_1_2> |
                                     store::assign,
                                 encode::value>>
      table_2_1;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_table_1
