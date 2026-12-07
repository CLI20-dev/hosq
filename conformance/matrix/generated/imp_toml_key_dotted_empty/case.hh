#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_dotted_empty {

using namespace hosq;
namespace t = hosq::types;

struct Schema_f__0_1 {
  hosq::Optional<"x", t::String> x_0;
};

struct Schema_x_1_2 {
  hosq::Optional<"", t::String> f__0;
};

struct Schema_a_2_3_f__0_4 {
  hosq::Optional<"", t::String> f__0;
};

struct Schema_a_2_3 {
  hosq::Optional<
      "", Elem<scan::object | decode::to<Schema_a_2_3_f__0_4> | store::assign,
               encode::value>>
      f__0;
};

struct Schema {
  hosq::Optional<"",
                 Elem<scan::object | decode::to<Schema_f__0_1> | store::assign,
                      encode::value>>
      f__0;
  hosq::Optional<"x",
                 Elem<scan::object | decode::to<Schema_x_1_2> | store::assign,
                      encode::value>>
      x_1;
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_2_3> | store::assign,
                      encode::value>>
      a_2;
};

}  // namespace matrix_cases::imp_toml_key_dotted_empty
