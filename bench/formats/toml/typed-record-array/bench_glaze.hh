#pragma once

#include <cstdlib>
#include <glaze/toml.hpp>
#include <string>
#include <string_view>

#include "workload.hh"

namespace hosq_bench::toml_typed_record_array {

inline auto decode_glaze(std::string_view input) -> PlainDoc {
  PlainDoc doc;
  if (glz::read_toml(doc, input)) std::abort();
  return doc;
}

inline void encode_glaze(const PlainDoc& doc, std::string& output) {
  if (glz::write_toml(doc, output)) std::abort();
}

}  // namespace hosq_bench::toml_typed_record_array
