#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_syw4 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"hr", t::Int64> hr_0;
  hosq::Optional<"avg", t::Float64> avg_1;
  hosq::Optional<"rbi", t::Int64> rbi_2;
};

}  // namespace matrix_cases::imp_yaml_syw4
