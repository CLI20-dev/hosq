#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::toml_special_keys_and_tables {

using namespace hosq;
namespace t = hosq::types;

struct Schema_nested_3_1 {
  hosq::Optional<"\346\227\245\346\234\254\350\252\236\343\202\255\343\203\274A",
                 t::String>
      _____A_0;
  hosq::Optional<"count", t::Int64> count_1;
};

struct Schema {
  hosq::Optional<"simple-key", t::String> simple_key_0;
  hosq::Optional<"key with spaces", t::Int64> key_with_spaces_1;
  hosq::Optional<"dotted.key", t::Bool> dotted_key_2;
  hosq::Optional<"nested", Elem<scan::object | decode::to<Schema_nested_3_1> |
                                    store::assign,
                                encode::value>>
      nested_3;
};

}  // namespace matrix_cases::toml_special_keys_and_tables
