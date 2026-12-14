#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_flexbuffers_8ba1438724bc {

using namespace hosq;
namespace t = hosq::types;

struct Schema_address_0_1_lines_1_2 {
  t::Int64 e_0;
  t::String e_1;
};

struct Schema_address_0_1 {
  hosq::Optional<"city", t::String> city_0;
  hosq::Optional<"lines",
                 Elem<scan::array | decode::to<Schema_address_0_1_lines_1_2> |
                          store::assign,
                      encode::value>>
      lines_1;
  hosq::Optional<"zip", t::Int64> zip_2;
};

struct Schema {
  hosq::Optional<"address", Elem<scan::object | decode::to<Schema_address_0_1> |
                                     store::assign,
                                 encode::value>>
      address_0;
  hosq::Optional<"name", t::Array<t::String>> name_1;
  hosq::Optional<"note", t::Null> note_2;
  hosq::Optional<"valid", t::Bool> valid_3;
};

}  // namespace matrix_cases::imp_flexbuffers_8ba1438724bc
