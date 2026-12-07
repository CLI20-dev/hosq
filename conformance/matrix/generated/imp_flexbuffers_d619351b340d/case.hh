#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_d619351b340d {

using namespace hosq;
namespace t = hosq::types;

struct Schema_mymap_5_1 {
  hosq::Optional<"foo", t::String> foo_0;
};

struct Schema_vec_6_2 {
  t::Int64 e_0;
  t::String e_1;
  t::Float64 e_2;
  t::Bytes e_3;
  t::Bool e_4;
  t::Float64 e_5;
};

struct Schema {
  hosq::Optional<"bar", t::Array<t::Int64>> bar_0;
  hosq::Optional<"bar3", t::Array<t::Int64>> bar3_1;
  hosq::Optional<"bool", t::Bool> bool_2;
  hosq::Optional<"bools", t::Array<t::Bool>> bools_3;
  hosq::Optional<"foo", t::Float64> foo_4;
  hosq::Optional<
      "mymap", Elem<scan::object | decode::to<Schema_mymap_5_1> | store::assign,
                    encode::value>>
      mymap_5;
  hosq::Optional<"vec",
                 Elem<scan::array | decode::to<Schema_vec_6_2> | store::assign,
                      encode::value>>
      vec_6;
};

}  // namespace matrix_cases::imp_flexbuffers_d619351b340d
