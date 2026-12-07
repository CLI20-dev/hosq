#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::json_null_and_booleans {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"nothing", t::Null> nothing_0;
  hosq::Optional<"yes", t::Bool> yes_1;
  hosq::Optional<"no", t::Bool> no_2;
  hosq::Optional<"nulls", t::Array<t::Null>> nulls_3;
};

}  // namespace matrix_cases::json_null_and_booleans
