#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_bool_bool {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"t", t::Bool> t_0;
  hosq::Optional<"f", t::Bool> f_1;
};

}  // namespace matrix_cases::imp_toml_bool_bool
