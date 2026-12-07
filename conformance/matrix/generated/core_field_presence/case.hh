#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_field_presence {

using namespace hosq;
namespace t = hosq::types;

struct Schema_users_0_Elem_1 {
  hosq::Field<"id", t::Int64> id_0;
  hosq::Default<"name", t::String> name_1{"guest"};
  hosq::Optional<"active", t::Bool> active_2;
};

struct Schema {
  hosq::Field<"users",
              t::Array<Elem<scan::object | decode::to<Schema_users_0_Elem_1> |
                                store::assign,
                            encode::value>>>
      users_0;
};

}  // namespace matrix_cases::core_field_presence
