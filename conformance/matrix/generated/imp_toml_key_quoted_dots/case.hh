#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_quoted_dots {

using namespace hosq;
namespace t = hosq::types;

struct Schema_plain_table_2_1 {
  hosq::Optional<"plain", t::Int64> plain_0;
  hosq::Optional<"with.dot", t::Int64> with_dot_1;
};

struct Schema_table_3_2_withdot_0_3 {
  hosq::Optional<"plain", t::Int64> plain_0;
  hosq::Optional<"key.with.dots", t::Int64> key_with_dots_1;
  hosq::Optional<"escaped.dot", t::Int64> escaped_dot_2;
};

struct Schema_table_3_2 {
  hosq::Optional<"withdot",
                 Elem<scan::object | decode::to<Schema_table_3_2_withdot_0_3> |
                          store::assign,
                      encode::value>>
      withdot_0;
};

struct Schema {
  hosq::Optional<"plain", t::Int64> plain_0;
  hosq::Optional<"with.dot", t::Int64> with_dot_1;
  hosq::Optional<
      "plain_table",
      Elem<scan::object | decode::to<Schema_plain_table_2_1> | store::assign,
           encode::value>>
      plain_table_2;
  hosq::Optional<
      "table", Elem<scan::object | decode::to<Schema_table_3_2> | store::assign,
                    encode::value>>
      table_3;
};

}  // namespace matrix_cases::imp_toml_key_quoted_dots
