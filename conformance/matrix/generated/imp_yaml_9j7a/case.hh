#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_9j7a {

using namespace hosq;
namespace t = hosq::types;

struct Schema_foo_0_1 {
  hosq::Optional<"bar", t::String> bar_0;
};

struct Schema {
  hosq::Optional<"foo",
                 Elem<scan::object | decode::to<Schema_foo_0_1> | store::assign,
                      encode::value>>
      foo_0;
};

}  // namespace matrix_cases::imp_yaml_9j7a
