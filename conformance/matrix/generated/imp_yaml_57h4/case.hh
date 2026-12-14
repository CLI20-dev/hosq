#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_57h4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_sequence_0_1 {
  t::String e_0;
  t::Array<t::String> e_1;
};

struct Schema_mapping_1_2 {
  hosq::Optional<"foo", t::String> foo_0;
};

struct Schema {
  hosq::Optional<"sequence", Elem<scan::array | decode::to<Schema_sequence_0_1> |
                                      store::assign,
                                  encode::value>>
      sequence_0;
  hosq::Optional<"mapping", Elem<scan::object | decode::to<Schema_mapping_1_2> |
                                     store::assign,
                                 encode::value>>
      mapping_1;
};

}  // namespace matrix_cases::imp_yaml_57h4
