#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_table_5 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_fruit_0_1 {
  hosq::Optional<"apple", t::Mapping<t::String, t::Int64>> apple_0;
  hosq::Optional<"orange", t::Mapping<t::String, t::Int64>> orange_1;
};

struct Schema {
  hosq::Optional<
      "fruit", Elem<scan::object | decode::to<Schema_fruit_0_1> | store::assign,
                    encode::value>>
      fruit_0;
  hosq::Optional<"animal", t::Mapping<t::String, t::Int64>> animal_1;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_table_5
