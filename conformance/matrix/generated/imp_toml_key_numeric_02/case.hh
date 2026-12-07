#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_numeric_02 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_f_1_0_1 {
  hosq::Optional<"2", t::Bool> f_2_0;
};

struct Schema {
  hosq::Optional<"1",
                 Elem<scan::object | decode::to<Schema_f_1_0_1> | store::assign,
                      encode::value>>
      f_1_0;
};

}  // namespace matrix_cases::imp_toml_key_numeric_02
