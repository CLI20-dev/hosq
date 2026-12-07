#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_json_y_array_with_several_null {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::Int64 e_0;
  t::Null e_1;
  t::Null e_2;
  t::Null e_3;
  t::Int64 e_4;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_json_y_array_with_several_null
