#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_cbor_vec_64 {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::Int64 e_0;
  t::Array<t::Int64> e_1;
  t::Array<t::Int64> e_2;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_cbor_vec_64
