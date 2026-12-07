#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_start {

using namespace hosq;
namespace t = hosq::types;

struct Schema__key_0_1 {
  hosq::Optional<"-key", t::Int64> _key_0;
};

struct Schema__key_1_2 {
  hosq::Optional<"_key", t::Int64> _key_0;
};

struct Schema_f_1key_2_3 {
  hosq::Optional<"1key", t::Int64> f_1key_0;
};

struct Schema___3_4 {
  hosq::Optional<"-", t::Int64> __0;
};

struct Schema___4_5 {
  hosq::Optional<"_", t::Int64> __0;
};

struct Schema_f_1_5_6 {
  hosq::Optional<"1", t::Int64> f_1_0;
};

struct Schema_____6_7 {
  hosq::Optional<"---", t::Int64> ____0;
};

struct Schema_____7_8 {
  hosq::Optional<"___", t::Int64> ____0;
};

struct Schema_f_111_8_9 {
  hosq::Optional<"111", t::Int64> f_111_0;
};

struct Schema_inline_9_10_____0_11 {
  hosq::Optional<"---", t::Int64> ____0;
  hosq::Optional<"___", t::Int64> ____1;
  hosq::Optional<"111", t::Int64> f_111_2;
};

struct Schema_inline_9_10 {
  hosq::Optional<"---",
                 Elem<scan::object | decode::to<Schema_inline_9_10_____0_11> |
                          store::assign,
                      encode::value>>
      ____0;
};

struct Schema {
  hosq::Optional<"-key",
                 Elem<scan::object | decode::to<Schema__key_0_1> | store::assign,
                      encode::value>>
      _key_0;
  hosq::Optional<"_key",
                 Elem<scan::object | decode::to<Schema__key_1_2> | store::assign,
                      encode::value>>
      _key_1;
  hosq::Optional<
      "1key", Elem<scan::object | decode::to<Schema_f_1key_2_3> | store::assign,
                   encode::value>>
      f_1key_2;
  hosq::Optional<"-",
                 Elem<scan::object | decode::to<Schema___3_4> | store::assign,
                      encode::value>>
      __3;
  hosq::Optional<"_",
                 Elem<scan::object | decode::to<Schema___4_5> | store::assign,
                      encode::value>>
      __4;
  hosq::Optional<"1",
                 Elem<scan::object | decode::to<Schema_f_1_5_6> | store::assign,
                      encode::value>>
      f_1_5;
  hosq::Optional<"---",
                 Elem<scan::object | decode::to<Schema_____6_7> | store::assign,
                      encode::value>>
      ____6;
  hosq::Optional<"___",
                 Elem<scan::object | decode::to<Schema_____7_8> | store::assign,
                      encode::value>>
      ____7;
  hosq::Optional<
      "111", Elem<scan::object | decode::to<Schema_f_111_8_9> | store::assign,
                  encode::value>>
      f_111_8;
  hosq::Optional<"inline", Elem<scan::object | decode::to<Schema_inline_9_10> |
                                    store::assign,
                                encode::value>>
      inline_9;
};

}  // namespace matrix_cases::imp_toml_key_start
