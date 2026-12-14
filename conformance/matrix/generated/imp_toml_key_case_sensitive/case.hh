#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_case_sensitive {

using namespace hosq;
namespace t = hosq::types;

struct Schema_section_1_1 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"NAME", t::String> NAME_1;
  hosq::Optional<"Name", t::String> Name_2;
};

struct Schema_Section_2_2 {
  hosq::Optional<"name", t::String> name_0;
  hosq::Optional<"\316\274", t::String> __1;
  hosq::Optional<"\316\234", t::String> __2;
  hosq::Optional<"M", t::String> M_3;
};

struct Schema {
  hosq::Optional<"sectioN", t::String> sectioN_0;
  hosq::Optional<"section", Elem<scan::object | decode::to<Schema_section_1_1> |
                                     store::assign,
                                 encode::value>>
      section_1;
  hosq::Optional<"Section", Elem<scan::object | decode::to<Schema_Section_2_2> |
                                     store::assign,
                                 encode::value>>
      Section_2;
};

}  // namespace matrix_cases::imp_toml_key_case_sensitive
