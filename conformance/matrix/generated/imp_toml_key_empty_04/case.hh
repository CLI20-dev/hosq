#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_empty_04 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_tbl_1_0_1 {
  hosq::Optional<"", t::Int64> f__0;
};

struct Schema_tbl_2_1_2_f__0_3 {
  hosq::Optional<"", t::Int64> f__0;
};

struct Schema_tbl_2_1_2 {
  hosq::Optional<"", Elem<scan::object | decode::to<Schema_tbl_2_1_2_f__0_3> |
                              store::assign,
                          encode::value>>
      f__0;
};

struct Schema_arr_tbl_1_2_Elem_4 {
  hosq::Optional<"", t::Int64> f__0;
};

struct Schema_arr_tbl_2_3_Elem_Elem_5 {
  hosq::Optional<"", t::Int64> f__0;
};

struct Schema {
  hosq::Optional<
      "tbl-1", Elem<scan::object | decode::to<Schema_tbl_1_0_1> | store::assign,
                    encode::value>>
      tbl_1_0;
  hosq::Optional<
      "tbl-2", Elem<scan::object | decode::to<Schema_tbl_2_1_2> | store::assign,
                    encode::value>>
      tbl_2_1;
  hosq::Optional<
      "arr-tbl-1",
      t::Array<Elem<scan::object | decode::to<Schema_arr_tbl_1_2_Elem_4> |
                        store::assign,
                    encode::value>>>
      arr_tbl_1_2;
  hosq::Optional<"arr-tbl-2",
                 t::Array<t::Array<Elem<
                     scan::object | decode::to<Schema_arr_tbl_2_3_Elem_Elem_5> |
                         store::assign,
                     encode::value>>>>
      arr_tbl_2_3;
};

}  // namespace matrix_cases::imp_toml_key_empty_04
