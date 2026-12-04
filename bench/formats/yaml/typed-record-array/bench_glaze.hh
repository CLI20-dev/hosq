#pragma once

#include <cstdlib>
#include <glaze/yaml.hpp>
#include <string>
#include <string_view>

#include "workload.hh"

namespace hosq_bench::yaml_typed_record_array {

inline auto decode_glaze(std::string_view input) -> PlainDoc {
  PlainDoc doc;
  if (glz::read_yaml(doc, input)) std::abort();
  return doc;
}

inline void encode_glaze(const PlainDoc& doc, std::string& output) {
  if (glz::write_yaml(doc, output)) std::abort();
}

}  // namespace hosq_bench::yaml_typed_record_array
