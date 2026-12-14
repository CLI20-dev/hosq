#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_yaml_s9e8 {

using namespace hosq;
namespace t = hosq::types;

struct Schema_mapping_1_1 {
  hosq::Optional<"sky", t::String> sky_0;
  hosq::Optional<"sea", t::String> sea_1;
};

struct Schema {
  hosq::Optional<"sequence", t::Array<t::String>> sequence_0;
  hosq::Optional<"mapping", Elem<scan::object | decode::to<Schema_mapping_1_1> |
                                     store::assign,
                                 encode::value>>
      mapping_1;
};

}  // namespace matrix_cases::imp_yaml_s9e8
