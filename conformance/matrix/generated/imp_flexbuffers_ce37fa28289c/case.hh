#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_ce37fa28289c {

using namespace hosq;
namespace t = hosq::types;

struct Schema_v_12_1 {
  t::Int64 e_0;
  t::Int64 e_1;
  t::Float64 e_2;
};

struct Schema {
  hosq::Optional<"b", t::Bool> b_0;
  hosq::Optional<"bb", t::Bytes> bb_1;
  hosq::Optional<"f", t::Float64> f_2;
  hosq::Optional<"ftv", t::Array<t::Float64>> ftv_3;
  hosq::Optional<"i", t::Int64> i_4;
  hosq::Optional<"if", t::Float64> if_5;
  hosq::Optional<"ii", t::Int64> ii_6;
  hosq::Optional<"iu", t::Int64> iu_7;
  hosq::Optional<"n", t::Null> n_8;
  hosq::Optional<"s", t::String> s_9;
  hosq::Optional<"tv", t::Array<t::Int64>> tv_10;
  hosq::Optional<"u", t::Int64> u_11;
  hosq::Optional<"v",
                 Elem<scan::array | decode::to<Schema_v_12_1> | store::assign,
                      encode::value>>
      v_12;
};

}  // namespace matrix_cases::imp_flexbuffers_ce37fa28289c
