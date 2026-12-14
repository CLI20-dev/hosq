#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_sub {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1_extend_1_2_more_1_3 {
  hosq::Optional<"key", t::Int64> key_0;
};

struct Schema_a_0_1_extend_1_2 {
  hosq::Optional<"key", t::Int64> key_0;
  hosq::Optional<
      "more", Elem<scan::object | decode::to<Schema_a_0_1_extend_1_2_more_1_3> |
                       store::assign,
                   encode::value>>
      more_1;
};

struct Schema_a_0_1 {
  hosq::Optional<"key", t::Int64> key_0;
  hosq::Optional<
      "extend",
      Elem<scan::object | decode::to<Schema_a_0_1_extend_1_2> | store::assign,
           encode::value>>
      extend_1;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_toml_table_sub
