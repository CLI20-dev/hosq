#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_string_mapping {

using namespace hosq;
namespace t = hosq::types;

struct Schema_endpoints_0_Val_1 {
  hosq::Optional<"port", t::Uint64> port_0;
  hosq::Optional<"secure", t::Bool> secure_1;
};

struct Schema {
  hosq::Optional<
      "endpoints",
      t::Mapping<t::String,
                 Elem<scan::object | decode::to<Schema_endpoints_0_Val_1> |
                          store::assign,
                      encode::value>>>
      endpoints_0;
};

}  // namespace matrix_cases::core_string_mapping
