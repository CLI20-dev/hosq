#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_empty {

using namespace hosq;
namespace t = hosq::types;

struct Schema_empty_in_array_2_1_E0_2 {
  hosq::Optional<"not_empty", t::Int64> not_empty_0;
};

struct Schema_empty_in_array_2_1 {
  Elem<scan::object | decode::to<Schema_empty_in_array_2_1_E0_2> | store::assign,
       encode::value>
      e_0;
  t::Mapping<t::String, t::Int64> e_1;
};

struct Schema_empty_in_array2_3_3_E1_4 {
  hosq::Optional<"not_empty", t::Int64> not_empty_0;
};

struct Schema_empty_in_array2_3_3 {
  t::Mapping<t::String, t::Int64> e_0;
  Elem<scan::object | decode::to<Schema_empty_in_array2_3_3_E1_4> |
           store::assign,
       encode::value>
      e_1;
};

struct Schema_nested_empty_5_5 {
  hosq::Optional<"empty", t::Mapping<t::String, t::Int64>> empty_0;
};

struct Schema {
  hosq::Optional<"empty1", t::Mapping<t::String, t::Int64>> empty1_0;
  hosq::Optional<"empty2", t::Mapping<t::String, t::Int64>> empty2_1;
  hosq::Optional<
      "empty_in_array",
      Elem<scan::array | decode::to<Schema_empty_in_array_2_1> | store::assign,
           encode::value>>
      empty_in_array_2;
  hosq::Optional<
      "empty_in_array2",
      Elem<scan::array | decode::to<Schema_empty_in_array2_3_3> | store::assign,
           encode::value>>
      empty_in_array2_3;
  hosq::Optional<"many_empty", t::Array<t::Mapping<t::String, t::Int64>>>
      many_empty_4;
  hosq::Optional<
      "nested_empty",
      Elem<scan::object | decode::to<Schema_nested_empty_5_5> | store::assign,
           encode::value>>
      nested_empty_5;
  hosq::Optional<"with_cmt", t::Mapping<t::String, t::Int64>> with_cmt_6;
};

}  // namespace matrix_cases::imp_toml_inline_table_empty
