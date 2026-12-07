#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_3gzx {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"First occurrence", t::String> First_occurrence_0;
  hosq::Optional<"Second occurrence", t::String> Second_occurrence_1;
  hosq::Optional<"Override anchor", t::String> Override_anchor_2;
  hosq::Optional<"Reuse anchor", t::String> Reuse_anchor_3;
};

}  // namespace matrix_cases::imp_yaml_3gzx
