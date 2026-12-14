#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_dotted_01 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_name_0_1 {
  hosq::Optional<"first", t::String> first_0;
  hosq::Optional<"last", t::String> last_1;
};

struct Schema_many_1_2_dots_0_3_dot_0_4_dot_0_5 {
  hosq::Optional<"dot", t::Int64> dot_0;
};

struct Schema_many_1_2_dots_0_3_dot_0_4 {
  hosq::Optional<
      "dot",
      Elem<scan::object | decode::to<Schema_many_1_2_dots_0_3_dot_0_4_dot_0_5> |
               store::assign,
           encode::value>>
      dot_0;
};

struct Schema_many_1_2_dots_0_3 {
  hosq::Optional<
      "dot", Elem<scan::object | decode::to<Schema_many_1_2_dots_0_3_dot_0_4> |
                      store::assign,
                  encode::value>>
      dot_0;
};

struct Schema_many_1_2 {
  hosq::Optional<
      "dots",
      Elem<scan::object | decode::to<Schema_many_1_2_dots_0_3> | store::assign,
           encode::value>>
      dots_0;
};

struct Schema {
  hosq::Optional<"name",
                 Elem<scan::object | decode::to<Schema_name_0_1> | store::assign,
                      encode::value>>
      name_0;
  hosq::Optional<"many",
                 Elem<scan::object | decode::to<Schema_many_1_2> | store::assign,
                      encode::value>>
      many_1;
};

}  // namespace matrix_cases::imp_toml_key_dotted_01
