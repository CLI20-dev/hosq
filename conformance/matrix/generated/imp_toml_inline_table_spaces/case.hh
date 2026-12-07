#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_inline_table_spaces {

using namespace hosq;
namespace t = hosq::types;

struct Schema_clap_1_0_1 {
  hosq::Optional<"version", t::String> version_0;
  hosq::Optional<"features", t::Array<t::String>> features_1;
};

struct Schema_clap_2_1_2_nest_2_3 {
  hosq::Optional<"a", t::String> a_0;
  hosq::Optional<"b", t::Array<t::Float64>> b_1;
};

struct Schema_clap_2_1_2 {
  hosq::Optional<"version", t::String> version_0;
  hosq::Optional<"features", t::Array<t::String>> features_1;
  hosq::Optional<
      "nest",
      Elem<scan::object | decode::to<Schema_clap_2_1_2_nest_2_3> | store::assign,
           encode::value>>
      nest_2;
};

struct Schema {
  hosq::Optional<"clap-1", Elem<scan::object | decode::to<Schema_clap_1_0_1> |
                                    store::assign,
                                encode::value>>
      clap_1_0;
  hosq::Optional<"clap-2", Elem<scan::object | decode::to<Schema_clap_2_1_2> |
                                    store::assign,
                                encode::value>>
      clap_2_1;
};

}  // namespace matrix_cases::imp_toml_inline_table_spaces
