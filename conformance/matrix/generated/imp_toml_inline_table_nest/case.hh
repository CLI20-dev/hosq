#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_nest {

using namespace hosq;
namespace t = hosq::types;

struct Schema_tbl_tbl_empty_0_1 {
  hosq::Optional<"tbl_0", t::Mapping<t::String, t::Int64>> tbl_0_0;
};

struct Schema_tbl_tbl_val_1_2_tbl_1_0_3 {
  hosq::Optional<"one", t::Int64> one_0;
};

struct Schema_tbl_tbl_val_1_2 {
  hosq::Optional<
      "tbl_1", Elem<scan::object | decode::to<Schema_tbl_tbl_val_1_2_tbl_1_0_3> |
                        store::assign,
                    encode::value>>
      tbl_1_0;
};

struct Schema_tbl_arr_tbl_2_4_arr_tbl_0_Elem_5 {
  hosq::Optional<"one", t::Int64> one_0;
};

struct Schema_tbl_arr_tbl_2_4 {
  hosq::Optional<
      "arr_tbl",
      t::Array<Elem<scan::object |
                        decode::to<Schema_tbl_arr_tbl_2_4_arr_tbl_0_Elem_5> |
                        store::assign,
                    encode::value>>>
      arr_tbl_0;
};

struct Schema_arr_tbl_tbl_3_Elem_6_tbl_0_7 {
  hosq::Optional<"one", t::Int64> one_0;
};

struct Schema_arr_tbl_tbl_3_Elem_6 {
  hosq::Optional<
      "tbl",
      Elem<scan::object | decode::to<Schema_arr_tbl_tbl_3_Elem_6_tbl_0_7> |
               store::assign,
           encode::value>>
      tbl_0;
};

struct Schema_arr_arr_tbl_val_5_Elem_Elem_8 {
  hosq::Optional<"one", t::Int64> one_0;
};

struct Schema_arr_arr_tbls_6_Elem_9_E0_10 {
  hosq::Optional<"one", t::Int64> one_0;
};

struct Schema_arr_arr_tbls_6_Elem_9_E1_11 {
  hosq::Optional<"two", t::Int64> two_0;
};

struct Schema_arr_arr_tbls_6_Elem_9 {
  Elem<scan::object | decode::to<Schema_arr_arr_tbls_6_Elem_9_E0_10> |
           store::assign,
       encode::value>
      e_0;
  Elem<scan::object | decode::to<Schema_arr_arr_tbls_6_Elem_9_E1_11> |
           store::assign,
       encode::value>
      e_1;
};

struct Schema {
  hosq::Optional<
      "tbl_tbl_empty",
      Elem<scan::object | decode::to<Schema_tbl_tbl_empty_0_1> | store::assign,
           encode::value>>
      tbl_tbl_empty_0;
  hosq::Optional<
      "tbl_tbl_val",
      Elem<scan::object | decode::to<Schema_tbl_tbl_val_1_2> | store::assign,
           encode::value>>
      tbl_tbl_val_1;
  hosq::Optional<
      "tbl_arr_tbl",
      Elem<scan::object | decode::to<Schema_tbl_arr_tbl_2_4> | store::assign,
           encode::value>>
      tbl_arr_tbl_2;
  hosq::Optional<
      "arr_tbl_tbl",
      t::Array<Elem<scan::object | decode::to<Schema_arr_tbl_tbl_3_Elem_6> |
                        store::assign,
                    encode::value>>>
      arr_tbl_tbl_3;
  hosq::Optional<"arr_arr_tbl_empty",
                 t::Array<t::Array<t::Mapping<t::String, t::Int64>>>>
      arr_arr_tbl_empty_4;
  hosq::Optional<
      "arr_arr_tbl_val",
      t::Array<t::Array<
          Elem<scan::object | decode::to<Schema_arr_arr_tbl_val_5_Elem_Elem_8> |
                   store::assign,
               encode::value>>>>
      arr_arr_tbl_val_5;
  hosq::Optional<
      "arr_arr_tbls",
      t::Array<Elem<scan::array | decode::to<Schema_arr_arr_tbls_6_Elem_9> |
                        store::assign,
                    encode::value>>>
      arr_arr_tbls_6;
};

}  // namespace matrix_cases::imp_toml_inline_table_nest
