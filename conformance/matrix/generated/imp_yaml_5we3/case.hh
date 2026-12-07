#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_5we3 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"explicit key", t::Null> explicit_key_0;
  hosq::Optional<"block key\n", t::Array<t::String>> block_key__1;
};

}  // namespace matrix_cases::imp_yaml_5we3
