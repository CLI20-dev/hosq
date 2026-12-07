#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_mixed_string_table {

using namespace hosq;
namespace t = hosq::types;

struct Schema_contributors_0_1_E1_2 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"email", t::String> email_1;
  hosq::Optional<"url", t::String> url_2;
};

struct Schema_contributors_0_1 {
  t::String e_0;
  Elem<scan::object | decode::to<Schema_contributors_0_1_E1_2> | store::assign,
       encode::value>
      e_1;
};

struct Schema_mixed_1_3_E0_4 {
  hosq::Optional<"k", t::String> k_0;
};

struct Schema_mixed_1_3 {
  Elem<scan::object | decode::to<Schema_mixed_1_3_E0_4> | store::assign,
       encode::value>
      e_0;
  t::String e_1;
  t::Int64 e_2;
};

struct Schema {
  hosq::Optional<
      "contributors",
      Elem<scan::array | decode::to<Schema_contributors_0_1> | store::assign,
           encode::value>>
      contributors_0;
  hosq::Optional<"mixed",
                 Elem<scan::array | decode::to<Schema_mixed_1_3> | store::assign,
                      encode::value>>
      mixed_1;
};

}  // namespace matrix_cases::imp_toml_array_mixed_string_table
