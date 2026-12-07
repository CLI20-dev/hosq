#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_5t43 {

using namespace hosq;
namespace t = hosq::types;

struct Value_Elem_1 {
  hosq::Optional<"key", t::String> key_0;
};

using Schema =
    t::Array<Elem<scan::object | decode::to<Value_Elem_1> | store::assign,
                  encode::value>>;

}  // namespace matrix_cases::imp_yaml_5t43
