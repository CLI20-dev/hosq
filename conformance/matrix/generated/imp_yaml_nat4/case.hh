#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_nat4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::String> a_0;
  hosq::Optional<"b", t::String> b_1;
  hosq::Optional<"c", t::String> c_2;
  hosq::Optional<"d", t::String> d_3;
  hosq::Optional<"e", t::String> e_4;
  hosq::Optional<"f", t::String> f_5;
  hosq::Optional<"g", t::String> g_6;
  hosq::Optional<"h", t::String> h_7;
};

}  // namespace matrix_cases::imp_yaml_nat4
