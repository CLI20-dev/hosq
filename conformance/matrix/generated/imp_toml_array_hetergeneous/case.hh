#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_array_hetergeneous {

using namespace hosq;
namespace t = hosq::types;

struct Schema_mixed_0_1 {
  t::Array<t::Int64> e_0;
  t::Array<t::String> e_1;
  t::Array<t::Float64> e_2;
};

struct Schema {
  hosq::Optional<"mixed",
                 Elem<scan::array | decode::to<Schema_mixed_0_1> | store::assign,
                      encode::value>>
      mixed_0;
};

}  // namespace matrix_cases::imp_toml_array_hetergeneous
