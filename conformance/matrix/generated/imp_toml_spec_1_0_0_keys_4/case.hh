#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_keys_4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_fruit_0_1 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"color", t::String> color_1;
  hosq::Optional<"flavor", t::String> flavor_2;
};

struct Schema {
  hosq::Optional<
      "fruit", Elem<scan::object | decode::to<Schema_fruit_0_1> | store::assign,
                    encode::value>>
      fruit_0;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_keys_4
