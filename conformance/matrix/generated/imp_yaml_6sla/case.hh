#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_6sla {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"foo\nbar:baz\tx \\$%^&*()x", t::Int64>
      foo_bar_baz_x_________x_0;
  hosq::Optional<"x\\ny:z\\tx $%^&*()x", t::Int64> x_ny_z_tx________x_1;
};

}  // namespace matrix_cases::imp_yaml_6sla
