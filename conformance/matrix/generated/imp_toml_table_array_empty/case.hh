#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_array_empty {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a", t::Array<t::Mapping<t::String, t::Int64>>> a_0;
};

}  // namespace matrix_cases::imp_toml_table_array_empty
