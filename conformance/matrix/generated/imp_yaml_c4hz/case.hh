#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_c4hz {

using namespace hosq;
namespace t = hosq::types;

struct Value_1_E0_2_center_0_3 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Value_1_E0_2 {
  hosq::Optional<"center", Elem<scan::object | decode::to<Value_1_E0_2_center_0_3> | store::assign,
                                encode::value>>
      center_0;
  hosq::Optional<"radius", t::Int64> radius_1;
};

struct Value_1_E1_4_start_0_5 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Value_1_E1_4_finish_1_6 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Value_1_E1_4 {
  hosq::Optional<"start", Elem<scan::object | decode::to<Value_1_E1_4_start_0_5> | store::assign,
                               encode::value>>
      start_0;
  hosq::Optional<"finish", Elem<scan::object | decode::to<Value_1_E1_4_finish_1_6> | store::assign,
                                encode::value>>
      finish_1;
};

struct Value_1_E2_7_start_0_8 {
  hosq::Optional<"x", t::Int64> x_0;
  hosq::Optional<"y", t::Int64> y_1;
};

struct Value_1_E2_7 {
  hosq::Optional<"start", Elem<scan::object | decode::to<Value_1_E2_7_start_0_8> | store::assign,
                               encode::value>>
      start_0;
  hosq::Optional<"color", t::Int64> color_1;
  hosq::Optional<"text", t::String> text_2;
};

struct Value_1 {
  Elem<scan::object | decode::to<Value_1_E0_2> | store::assign, encode::value> e_0;
  Elem<scan::object | decode::to<Value_1_E1_4> | store::assign, encode::value> e_1;
  Elem<scan::object | decode::to<Value_1_E2_7> | store::assign, encode::value> e_2;
};

using Schema = Elem<scan::array | decode::to<Value_1> | store::assign, encode::value>;

}  // namespace matrix_cases::imp_yaml_c4hz
