#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_array_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_nested_mixed_array_3_1 {
  t::Array<t::Int64> e_0;
  t::Array<t::String> e_1;
};

struct Schema_numbers_5_2 {
  t::Float64 e_0;
  t::Float64 e_1;
  t::Float64 e_2;
  t::Int64 e_3;
  t::Int64 e_4;
  t::Int64 e_5;
};

struct Schema_contributors_6_3_E1_4 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"email", t::String> email_1;
  hosq::Optional<"url", t::String> url_2;
};

struct Schema_contributors_6_3 {
  t::String e_0;
  Elem<scan::object | decode::to<Schema_contributors_6_3_E1_4> | store::assign,
       encode::value>
      e_1;
};

struct Schema {
  hosq::Optional<"integers", t::Array<t::Int64>> integers_0;
  hosq::Optional<"colors", t::Array<t::String>> colors_1;
  hosq::Optional<"nested_arrays_of_ints", t::Array<t::Array<t::Int64>>>
      nested_arrays_of_ints_2;
  hosq::Optional<"nested_mixed_array",
                 Elem<scan::array | decode::to<Schema_nested_mixed_array_3_1> |
                          store::assign,
                      encode::value>>
      nested_mixed_array_3;
  hosq::Optional<"string_array", t::Array<t::String>> string_array_4;
  hosq::Optional<"numbers", Elem<scan::array | decode::to<Schema_numbers_5_2> |
                                     store::assign,
                                 encode::value>>
      numbers_5;
  hosq::Optional<
      "contributors",
      Elem<scan::array | decode::to<Schema_contributors_6_3> | store::assign,
           encode::value>>
      contributors_6;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_array_0
