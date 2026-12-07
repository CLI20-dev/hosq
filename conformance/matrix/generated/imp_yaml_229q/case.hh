#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_229q {

using namespace hosq;
namespace t = hosq::types;

struct Value_Elem_1 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"hr", t::Int64> hr_1;
  hosq::Optional<"avg", t::Float64> avg_2;
};

using Schema =
    t::Array<Elem<scan::object | decode::to<Value_Elem_1> | store::assign,
                  encode::value>>;

}  // namespace matrix_cases::imp_yaml_229q
