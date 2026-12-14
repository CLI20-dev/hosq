#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_74h7 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::String> a_0;
  hosq::Optional<"c", t::Int64> c_1;
  hosq::Optional<"e", t::String> e_2;
  hosq::Optional<"g", t::String> g_3;
  hosq::Optional<"23", t::Bool> f_23_4;
};

}  // namespace matrix_cases::imp_yaml_74h7
