#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_zwk4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Int64> a_0;
  hosq::Optional<"b", t::Null> b_1;
  hosq::Optional<"c", t::Int64> c_2;
};

}  // namespace matrix_cases::imp_yaml_zwk4
