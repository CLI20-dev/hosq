#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_r52l {

using namespace hosq;
namespace t = hosq::types;

struct Schema_top1_0_1_E1_2 {
  hosq::Optional<"key2", t::String> key2_0;
};

struct Schema_top1_0_1 {
  t::String e_0;
  Elem<scan::object | decode::to<Schema_top1_0_1_E1_2> | store::assign,
       encode::value>
      e_1;
  t::String e_2;
};

struct Schema {
  hosq::Optional<"top1",
                 Elem<scan::array | decode::to<Schema_top1_0_1> | store::assign,
                      encode::value>>
      top1_0;
  hosq::Optional<"top2", t::String> top2_1;
};

}  // namespace matrix_cases::imp_yaml_r52l
