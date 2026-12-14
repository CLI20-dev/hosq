#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_spec_1_0_0_keys_3 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_physical_1_1 {
  hosq::Optional<"color", t::String> color_0;
  hosq::Optional<"shape", t::String> shape_1;
};

struct Schema_site_2_2 {
  hosq::Optional<"google.com", t::Bool> google_com_0;
};

struct Schema {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<
      "physical",
      Elem<scan::object | decode::to<Schema_physical_1_1> | store::assign,
           encode::value>>
      physical_1;
  hosq::Optional<"site",
                 Elem<scan::object | decode::to<Schema_site_2_2> | store::assign,
                      encode::value>>
      site_2;
};

}  // namespace matrix_cases::imp_toml_spec_1_0_0_keys_3
