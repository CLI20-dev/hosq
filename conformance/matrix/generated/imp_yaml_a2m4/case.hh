#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_a2m4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_a_0_1 {
  t::String e_0;
  t::Array<t::String> e_1;
};

struct Schema {
  hosq::Optional<"a",
                 Elem<scan::array | decode::to<Schema_a_0_1> | store::assign,
                      encode::value>>
      a_0;
};

}  // namespace matrix_cases::imp_yaml_a2m4
