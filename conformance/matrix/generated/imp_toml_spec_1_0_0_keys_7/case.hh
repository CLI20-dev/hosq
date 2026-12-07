#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_keys_7 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_f_3_0_1 {
  hosq::Optional<"14159", t::String> f_14159_0;
};

struct Schema {
  hosq::Optional<"3",
                 Elem<scan::object | decode::to<Schema_f_3_0_1> | store::assign,
                      encode::value>>
      f_3_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_keys_7
