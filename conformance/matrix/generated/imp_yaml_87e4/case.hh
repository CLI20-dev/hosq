#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_87e4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_implicit_block_key_0_Elem_1 {
  hosq::Optional<"implicit flow key", t::String> implicit_flow_key_0;
};

struct Schema {
  hosq::Optional<
      "implicit block key",
      t::Array<
          Elem<scan::object | decode::to<Schema_implicit_block_key_0_Elem_1> |
                   store::assign,
               encode::value>>>
      implicit_block_key_0;
};

}  // namespace matrix_cases::imp_yaml_87e4
