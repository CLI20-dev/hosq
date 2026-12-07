#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_9u5k {

using namespace hosq;
namespace t = hosq::types;

struct Value_Elem_1 {
  hosq::Optional<"item", t::String> item_0;
  hosq::Optional<"quantity", t::Int64> quantity_1;
};

using Schema =
    t::Array<Elem<scan::object | decode::to<Value_Elem_1> | store::assign,
                  encode::value>>;

}  // namespace matrix_cases::imp_yaml_9u5k
