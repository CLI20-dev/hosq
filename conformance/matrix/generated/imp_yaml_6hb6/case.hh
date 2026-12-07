#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_6hb6 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_Not_indented_0_1 {
  hosq::Optional<"By one space", t::String> By_one_space_0;
  hosq::Optional<"Flow style", t::Array<t::String>> Flow_style_1;
};

struct Schema {
  hosq::Optional<
      "Not indented",
      Elem<scan::object | decode::to<Schema_Not_indented_0_1> | store::assign,
           encode::value>>
      Not_indented_0;
};

}  // namespace matrix_cases::imp_yaml_6hb6
