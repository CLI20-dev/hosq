#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_keyword_with_values {

using namespace hosq;
namespace t = hosq::types;

struct Schema_true_0_1 {
  hosq::Optional<"k", t::Int64> k_0;
};

struct Schema_false_1_2 {
  hosq::Optional<"k", t::Int64> k_0;
};

struct Schema_inf_2_3 {
  hosq::Optional<"k", t::Int64> k_0;
};

struct Schema_nan_3_4 {
  hosq::Optional<"k", t::Int64> k_0;
};

struct Schema {
  hosq::Optional<"true",
                 Elem<scan::object | decode::to<Schema_true_0_1> | store::assign,
                      encode::value>>
      true_0;
  hosq::Optional<
      "false", Elem<scan::object | decode::to<Schema_false_1_2> | store::assign,
                    encode::value>>
      false_1;
  hosq::Optional<"inf",
                 Elem<scan::object | decode::to<Schema_inf_2_3> | store::assign,
                      encode::value>>
      inf_2;
  hosq::Optional<"nan",
                 Elem<scan::object | decode::to<Schema_nan_3_4> | store::assign,
                      encode::value>>
      nan_3;
};

}  // namespace matrix_cases::imp_toml_table_keyword_with_values
