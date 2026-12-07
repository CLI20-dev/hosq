#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_2e4a3a75bc46 {

using namespace hosq;
namespace t = hosq::types;

struct Value_1 {
  t::String e_0;
  t::Int64 e_1;
};

using Schema =
    Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_flexbuffers_2e4a3a75bc46
