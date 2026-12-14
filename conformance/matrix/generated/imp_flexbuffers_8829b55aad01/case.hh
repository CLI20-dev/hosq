#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_8829b55aad01 {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::String e_0;
  t::Int64 e_1;
  t::Array<t::Int64> e_2;
  t::String e_3;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_flexbuffers_8829b55aad01
