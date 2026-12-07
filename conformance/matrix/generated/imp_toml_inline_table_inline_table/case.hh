#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_inline_table {

using namespace hosq;
namespace t = hosq::types;

struct Schema_name_0_1 {
  hosq::Optional<"first", t::String> first_0;
  hosq::Optional<"last", t::String> last_1;
};

struct Schema_point_1_2 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Schema_simple_2_3 {
  hosq::Optional<"a", t::Int64> a_0;
};

struct Schema_str_key_3_4 {
  hosq::Optional<"a", t::Int64> a_0;
};

struct Schema_table_array_4_5_E0_6 {
  hosq::Optional<"a", t::Int64> a_0;
};

struct Schema_table_array_4_5_E1_7 {
  hosq::Optional<"b", t::Int64> b_0;
};

struct Schema_table_array_4_5 {
  Elem<scan::object | decode::to<Schema_table_array_4_5_E0_6> | store::assign,
       encode::value>
      e_0;
  Elem<scan::object | decode::to<Schema_table_array_4_5_E1_7> | store::assign,
       encode::value>
      e_1;
};

struct Schema {
  hosq::Optional<"name",
                 Elem<scan::object | decode::to<Schema_name_0_1> | store::assign,
                      encode::value>>
      name_0;
  hosq::Optional<
      "point", Elem<scan::object | decode::to<Schema_point_1_2> | store::assign,
                    encode::value>>
      point_1;
  hosq::Optional<"simple", Elem<scan::object | decode::to<Schema_simple_2_3> |
                                    store::assign,
                                encode::value>>
      simple_2;
  hosq::Optional<"str-key", Elem<scan::object | decode::to<Schema_str_key_3_4> |
                                     store::assign,
                                 encode::value>>
      str_key_3;
  hosq::Optional<
      "table-array",
      Elem<scan::array | decode::to<Schema_table_array_4_5> | store::assign,
           encode::value>>
      table_array_4;
};

}  // namespace matrix_cases::imp_toml_inline_table_inline_table
