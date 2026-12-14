#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_4zym {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"plain", t::String> plain_0;
  hosq::Optional<"quoted", t::String> quoted_1;
  hosq::Optional<"block", t::String> block_2;
};

}  // namespace matrix_cases::imp_yaml_4zym
