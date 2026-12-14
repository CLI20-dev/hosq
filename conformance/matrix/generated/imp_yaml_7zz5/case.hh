#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_7zz5 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_nested_sequences_0_1 {
  t::Array<t::Array<t::Array<t::Int64>>> e_0;
  t::Array<t::Array<t::Mapping<t::String, t::Int64>>> e_1;
};

struct Schema {
  hosq::Optional<
      "nested sequences",
      Elem<scan::array | decode::to<Schema_nested_sequences_0_1> | store::assign,
           encode::value>>
      nested_sequences_0;
  hosq::Optional<"key1", t::Array<t::Int64>> key1_1;
  hosq::Optional<"key2", t::Mapping<t::String, t::Int64>> key2_2;
};

}  // namespace matrix_cases::imp_yaml_7zz5
