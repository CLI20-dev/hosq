#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_like_date {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_6_1_f_2001_02_09_1_2 {
  hosq::Optional<"2001-02-10", t::Int64> f_2001_02_10_0;
};

struct Schema_a_6_1 {
  hosq::Optional<"2001-02-08", t::Int64> f_2001_02_08_0;
  hosq::Optional<"2001-02-09",
                 Elem<scan::object | decode::to<Schema_a_6_1_f_2001_02_09_1_2> |
                          store::assign,
                      encode::value>>
      f_2001_02_09_1;
};

struct Schema_f_2001_02_11_7_3_a_0_4 {
  hosq::Optional<"2001-02-12", t::Int64> f_2001_02_12_0;
};

struct Schema_f_2001_02_11_7_3 {
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_f_2001_02_11_7_3_a_0_4> |
                          store::assign,
                      encode::value>>
      a_0;
};

struct Schema_f_2002_01_02_8_5_f_2024_01_03_1_6 {
  hosq::Optional<"k", t::Int64> k_0;
};

struct Schema_f_2002_01_02_8_5 {
  hosq::Optional<"k", t::Int64> k_0;
  hosq::Optional<
      "2024-01-03",
      Elem<scan::object | decode::to<Schema_f_2002_01_02_8_5_f_2024_01_03_1_6> |
               store::assign,
           encode::value>>
      f_2024_01_03_1;
};

struct Schema_f_2002_01_04_9_Elem_7 {
  hosq::Optional<"k", t::Int64> k_0;
};

struct Schema {
  hosq::Optional<"2001-02-03", t::Int64> f_2001_02_03_0;
  hosq::Optional<"2001-02-04", t::Int64> f_2001_02_04_1;
  hosq::Optional<"2001-02-05", t::Int64> f_2001_02_05_2;
  hosq::Optional<"2001-02-06T15:16:17+01:00", t::Int64>
      f_2001_02_06T15_16_17_01_00_3;
  hosq::Optional<"2001-02-07T15:16:17", t::Int64> f_2001_02_07T15_16_17_4;
  hosq::Optional<"15:16:17", t::Int64> f_15_16_17_5;
  hosq::Optional<"a",
                 Elem<scan::object | decode::to<Schema_a_6_1> | store::assign,
                      encode::value>>
      a_6;
  hosq::Optional<
      "2001-02-11",
      Elem<scan::object | decode::to<Schema_f_2001_02_11_7_3> | store::assign,
           encode::value>>
      f_2001_02_11_7;
  hosq::Optional<
      "2002-01-02",
      Elem<scan::object | decode::to<Schema_f_2002_01_02_8_5> | store::assign,
           encode::value>>
      f_2002_01_02_8;
  hosq::Optional<
      "2002-01-04",
      t::Array<Elem<scan::object | decode::to<Schema_f_2002_01_04_9_Elem_7> |
                        store::assign,
                    encode::value>>>
      f_2002_01_04_9;
};

}  // namespace matrix_cases::imp_toml_key_like_date
