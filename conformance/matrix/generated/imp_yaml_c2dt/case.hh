#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_c2dt {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"adjacent", t::String> adjacent_0;
  hosq::Optional<"readable", t::String> readable_1;
  hosq::Optional<"empty", t::Null> empty_2;
};

}  // namespace matrix_cases::imp_yaml_c2dt
