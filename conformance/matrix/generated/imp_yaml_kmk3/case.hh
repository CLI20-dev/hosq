#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_kmk3 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_foo_0_1 {
  hosq::Optional<"bar", t::Int64> bar_0;
};

struct Schema {
  hosq::Optional<"foo",
                 Elem<scan::object | decode::to<Schema_foo_0_1> | store::assign,
                      encode::value>>
      foo_0;
  hosq::Optional<"baz", t::Int64> baz_1;
};

}  // namespace matrix_cases::imp_yaml_kmk3
