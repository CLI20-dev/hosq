#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_key_space {

using namespace hosq;
namespace t = hosq::types;

struct Schema__tbl__3_1 {
  hosq::Optional<"\ttab\ttab\t", t::String> _tab_tab__0;
};

struct Schema {
  hosq::Optional<"a b", t::Int64> a_b_0;
  hosq::Optional<" c d ", t::Int64> _c_d__1;
  hosq::Optional<"  much \t\t  whitespace  \t\n  \r\n  ", t::Int64>
      __much_____whitespace___________2;
  hosq::Optional<
      " tbl ", Elem<scan::object | decode::to<Schema__tbl__3_1> | store::assign,
                    encode::value>>
      _tbl__3;
};

}  // namespace matrix_cases::imp_toml_key_space
