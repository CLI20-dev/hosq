#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_6jwb {

using namespace hosq;
namespace t = hosq::types;

struct Schema_foo_0_1_E1_2 {
  hosq::Optional<"key", t::String> key_0;
};

struct Schema_foo_0_1 {
  t::String e_0;
  Elem<scan::object | decode::to<Schema_foo_0_1_E1_2> | store::assign,
       encode::value>
      e_1;
};

struct Schema {
  hosq::Optional<"foo",
                 Elem<scan::array | decode::to<Schema_foo_0_1> | store::assign,
                      encode::value>>
      foo_0;
};

}  // namespace matrix_cases::imp_yaml_6jwb
