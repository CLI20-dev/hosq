#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_array_of_structs {

using namespace hosq;
namespace t = hosq::types;

struct Schema_users_0_Elem_1 {
  hosq::Optional<"id", t::Uint64> id_0;
  hosq::Optional<"name", t::String> name_1;
  hosq::Optional<"scores", t::Array<t::Int64>> scores_2;
};

struct Schema {
  hosq::Optional<"users",
                 t::Array<Elem<scan::object | decode::to<Schema_users_0_Elem_1> |
                                   store::assign,
                               encode::value>>>
      users_0;
  hosq::Optional<"matrix", t::Array<t::Array<t::Int64>>> matrix_1;
};

}  // namespace matrix_cases::core_array_of_structs
