#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_keys_5 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_apple_0_1 {
  hosq::Optional<"type", t::String> type_0;
  hosq::Optional<"skin", t::String> skin_1;
  hosq::Optional<"color", t::String> color_2;
};

struct Schema_orange_1_2 {
  hosq::Optional<"type", t::String> type_0;
  hosq::Optional<"skin", t::String> skin_1;
  hosq::Optional<"color", t::String> color_2;
};

struct Schema {
  hosq::Optional<
      "apple", Elem<scan::object | decode::to<Schema_apple_0_1> | store::assign,
                    encode::value>>
      apple_0;
  hosq::Optional<"orange", Elem<scan::object | decode::to<Schema_orange_1_2> |
                                    store::assign,
                                encode::value>>
      orange_1;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_keys_5
