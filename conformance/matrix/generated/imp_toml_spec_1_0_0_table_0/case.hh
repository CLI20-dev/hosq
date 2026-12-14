#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_table_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"table", t::Mapping<t::String, t::Int64>> table_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_table_0
