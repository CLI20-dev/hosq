#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_2ebw {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"a!\"#$%&'()*+,-./09:;<=>?@AZ[\\]^_`az{|}~", t::String>
      a_______________09_______AZ______az_____0;
  hosq::Optional<"?foo", t::String> _foo_1;
  hosq::Optional<":foo", t::String> _foo_2;
  hosq::Optional<"-foo", t::String> _foo_3;
  hosq::Optional<"this is#not", t::String> this_is_not_4;
};

}  // namespace matrix_cases::imp_yaml_2ebw
