#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_array_heterogeneous {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::Null e_0;
  t::Int64 e_1;
  t::String e_2;
  t::Mapping<t::String, t::Int64> e_3;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_json_y_array_heterogeneous
