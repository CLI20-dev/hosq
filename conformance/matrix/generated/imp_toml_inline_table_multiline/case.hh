#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_multiline {

using namespace hosq;
namespace t = hosq::types;

struct Schema_tbl_multiline_0_1 {
  hosq::Optional<"a", t::Int64> a_0;
  hosq::Optional<"b", t::String> b_1;
  hosq::Optional<"c", t::String> c_2;
  hosq::Optional<"d", t::Int64> d_3;
};

struct Schema {
  hosq::Optional<
      "tbl_multiline",
      Elem<scan::object | decode::to<Schema_tbl_multiline_0_1> | store::assign,
           encode::value>>
      tbl_multiline_0;
};

}  // namespace matrix_cases::imp_toml_inline_table_multiline
