#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_6kgn {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Null> a_0;
  hosq::Optional<"b", t::Null> b_1;
};

}  // namespace matrix_cases::imp_yaml_6kgn
