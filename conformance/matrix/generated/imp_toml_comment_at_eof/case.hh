#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_comment_at_eof {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"key", t::String> key_0;
};

}  // namespace matrix_cases::imp_toml_comment_at_eof
