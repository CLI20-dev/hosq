#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::json_root_array_of_objects {

using namespace hosq;
namespace t = hosq::types;

struct Value_Elem_1 {
  hosq::Optional<"k", t::String> k_0;
  hosq::Optional<"v", t::Int64> v_1;
};

using Schema =
    t::Array<Elem<scan::object | decode::to<Value_Elem_1> | store::assign,
                  encode::value>>;

}  // namespace matrix_cases::json_root_array_of_objects
