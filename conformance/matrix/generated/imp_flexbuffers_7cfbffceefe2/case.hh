#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_7cfbffceefe2 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_ccc_1_1 {
  t::String e_0;
  t::Int64 e_1;
  t::Bool e_2;
  t::Null e_3;
  t::Bool e_4;
};

struct Schema {
  hosq::Optional<"aaa", t::Float64> aaa_0;
  hosq::Optional<"ccc",
                 Elem<scan::array | decode::to<Schema_ccc_1_1> | store::assign,
                      encode::value>>
      ccc_1;
  hosq::Optional<"zzz", t::Int64> zzz_2;
};

}  // namespace matrix_cases::imp_flexbuffers_7cfbffceefe2
