#pragma once

#include <cstddef>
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

struct Glaze {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }
  static auto read(std::string_view input) -> PlainDoc { return decode_glaze(input); }
  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string output;
    output.reserve(reserve);
    return output;
  }
  static void write(const PlainDoc& doc, std::string& output) {
    output.clear();
    encode_glaze(doc, output);
  }
  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::toml_typed_record_array
