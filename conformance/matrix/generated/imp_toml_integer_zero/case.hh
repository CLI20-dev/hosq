#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_integer_zero {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"d1", t::Int64> d1_0;
  hosq::Optional<"d2", t::Int64> d2_1;
  hosq::Optional<"d3", t::Int64> d3_2;
  hosq::Optional<"h1", t::Int64> h1_3;
  hosq::Optional<"h2", t::Int64> h2_4;
  hosq::Optional<"h3", t::Int64> h3_5;
  hosq::Optional<"o1", t::Int64> o1_6;
  hosq::Optional<"a2", t::Int64> a2_7;
  hosq::Optional<"a3", t::Int64> a3_8;
  hosq::Optional<"b1", t::Int64> b1_9;
  hosq::Optional<"b2", t::Int64> b2_10;
  hosq::Optional<"b3", t::Int64> b3_11;
};

}  // namespace matrix_cases::imp_toml_integer_zero
