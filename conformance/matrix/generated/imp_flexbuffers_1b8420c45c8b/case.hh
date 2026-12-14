#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_1b8420c45c8b {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::Float64 e_0;
  t::String e_1;
  t::Int64 e_2;
  t::Bool e_3;
  t::Int64 e_4;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_flexbuffers_1b8420c45c8b
