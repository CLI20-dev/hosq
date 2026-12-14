#pragma once

#include "verify/nlohmann.hh"

namespace hosq_bench::read_json::long_escaped {

struct NativeReader : json_bench::NlohmannReader {
  static auto read(std::string_view wire) -> nlohmann::json {
    return nlohmann::json::parse(wire.begin(), wire.end());
  }
};

}  // namespace hosq_bench::read_json::long_escaped
