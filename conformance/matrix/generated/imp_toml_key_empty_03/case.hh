#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_empty_03 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"", t::Int64> f__0;
};

}  // namespace matrix_cases::imp_toml_key_empty_03
