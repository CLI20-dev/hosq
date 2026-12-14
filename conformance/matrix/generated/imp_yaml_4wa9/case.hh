#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_4wa9 {

using namespace hosq;
namespace t = hosq::types;

struct Value_Elem_1 {
  hosq::Optional<"aaa", t::String> aaa_0;
  hosq::Optional<"bbb", t::String> bbb_1;
};

using Schema =
    t::Array<Elem<scan::object | decode::to<Value_Elem_1> | store::assign,
                  encode::value>>;

}  // namespace matrix_cases::imp_yaml_4wa9
