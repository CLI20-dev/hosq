#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_dc7x {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::String> a_0;
  hosq::Optional<"seq", t::Array<t::String>> seq_1;
  hosq::Optional<"c", t::String> c_2;
};

}  // namespace matrix_cases::imp_yaml_dc7x
