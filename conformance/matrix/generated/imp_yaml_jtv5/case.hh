#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_jtv5 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a true", t::String> a_true_0;
  hosq::Optional<"e 42", t::Null> e_42_1;
};

}  // namespace matrix_cases::imp_yaml_jtv5
