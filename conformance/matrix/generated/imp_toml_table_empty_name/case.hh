#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_empty_name {

using namespace hosq;
namespace t = hosq::types;

struct Schema_f__0_1_a_1_2 {
  hosq::Optional<"x", t::Int64> x_0;
};

struct Schema_f__0_1 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<
      "a", Elem<scan::object | decode::to<Schema_f__0_1_a_1_2> | store::assign,
                encode::value>>
      a_1;
};

struct Schema_a_1_3_f__0_4 {
  hosq::Optional<"x", t::Int64> x_0;
};

struct Schema_a_1_3 {
  hosq::Optional<
      "", Elem<scan::object | decode::to<Schema_a_1_3_f__0_4> | store::assign,
               encode::value>>
      f__0;
};

struct Schema {
  hosq::Optional<"",
                 Elem<scan::object | decode::to<Schema_f__0_1> | store::assign,
                      encode::value>>
      f__0;
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_1_3> | store::assign,
                      encode::value>>
      a_1;
};

}  // namespace matrix_cases::imp_toml_table_empty_name
