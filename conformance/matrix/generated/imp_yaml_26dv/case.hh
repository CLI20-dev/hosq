#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_26dv {

using namespace hosq;
namespace t = hosq::types;

struct Schema_top1_0_1 {
  hosq::Optional<"key1", t::String> key1_0;
};

struct Schema_top2_1_2 {
  hosq::Optional<"key2", t::String> key2_0;
};

struct Schema_top3_2_3 {
  hosq::Optional<"scalar1", t::String> scalar1_0;
};

struct Schema_top4_3_4 {
  hosq::Optional<"scalar2", t::String> scalar2_0;
};

struct Schema_top6_5_5 {
  hosq::Optional<"key6", t::String> key6_0;
};

struct Schema {
  hosq::Optional<"top1",
                 Elem<scan::object | decode::to<Schema_top1_0_1> | store::assign,
                      encode::value>>
      top1_0;
  hosq::Optional<"top2",
                 Elem<scan::object | decode::to<Schema_top2_1_2> | store::assign,
                      encode::value>>
      top2_1;
  hosq::Optional<"top3",
                 Elem<scan::object | decode::to<Schema_top3_2_3> | store::assign,
                      encode::value>>
      top3_2;
  hosq::Optional<"top4",
                 Elem<scan::object | decode::to<Schema_top4_3_4> | store::assign,
                      encode::value>>
      top4_3;
  hosq::Optional<"top5", t::String> top5_4;
  hosq::Optional<"top6",
                 Elem<scan::object | decode::to<Schema_top6_5_5> | store::assign,
                      encode::value>>
      top6_5;
};

}  // namespace matrix_cases::imp_yaml_26dv
