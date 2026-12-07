#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_end_in_bool {

using namespace hosq;
namespace t = hosq::types;

struct Schema_black_0_1 {
  hosq::Optional<"python", t::String> python_0;
  hosq::Optional<"version", t::String> version_1;
  hosq::Optional<"allow_prereleases", t::Bool> allow_prereleases_2;
};

struct Schema {
  hosq::Optional<
      "black", Elem<scan::object | decode::to<Schema_black_0_1> | store::assign,
                    encode::value>>
      black_0;
};

}  // namespace matrix_cases::imp_toml_inline_table_end_in_bool
