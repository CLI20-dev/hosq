#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_uint_min_max_values {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::Int64 e_0;
  t::Int64 e_1;
  t::Int64 e_2;
  t::Int64 e_3;
  t::Uint64 e_4;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_flexbuffers_uint_min_max_values
