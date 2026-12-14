#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_valid_multibyte {

using namespace hosq;
namespace t = hosq::types;

struct Schema_____0_1_sub_1_2______4_3 {
  hosq::Optional<"\317\211\316\273\303\241\306\255?", t::String> ______0;
  hosq::Optional<"multi_line_array", t::Array<t::String>> multi_line_array_1;
};

struct Schema_____0_1_sub_1_2 {
  hosq::Optional<
      "\360\235\225\222\360\235\225\243\360\235\225\243\360\235\225\222\360\235"
      "\225\252",
      t::Array<t::String>>
      ______0;
  hosq::Optional<
      "\360\235\225\222\360\235\225\243\360\235\225\243\360\235\225\222\360\235"
      "\225\252\360\235\237\232",
      t::Array<t::String>>
      _______1;
  hosq::Optional<"another_test_string", t::String> another_test_string_2;
  hosq::Optional<"escapes", t::String> escapes_3;
  hosq::Optional<
      "\316\262\303\257\306\255#",
      Elem<scan::object | decode::to<Schema_____0_1_sub_1_2______4_3> |
               store::assign,
           encode::value>>
      _____4;
};

struct Schema_____0_1 {
  hosq::Optional<"string", t::String> string_0;
  hosq::Optional<"sub", Elem<scan::object | decode::to<Schema_____0_1_sub_1_2> |
                                 store::assign,
                             encode::value>>
      sub_1;
};

struct Schema {
  hosq::Optional<"\360\235\220\255\360\235\220\233\360\235\220\245",
                 Elem<scan::object | decode::to<Schema_____0_1> | store::assign,
                      encode::value>>
      ____0;
};

}  // namespace matrix_cases::imp_toml_valid_multibyte
