#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_h2rw {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"foo", t::Int64> foo_0;
  hosq::Optional<"bar", t::Int64> bar_1;
  hosq::Optional<"text", t::String> text_2;
};

}  // namespace matrix_cases::imp_yaml_h2rw
