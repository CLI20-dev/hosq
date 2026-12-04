#pragma once

#include <cstdint>
#include <cstdlib>
#include <glaze/bson.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "input.hh"

namespace hosq_bench::bson_typed_record_array {

inline auto decode_glaze(std::string_view wire) -> PlainDoc {
  PlainDoc out;
  if (glz::read_bson(out, wire)) {
    std::cerr << "Glaze BSON decode failed\n";
    std::abort();
  }
  return out;
}

inline auto encode_glaze(const PlainDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  if (glz::write_bson(doc, out)) {
    std::cerr << "Glaze BSON encode failed\n";
    std::abort();
  }
  return out.size();
}

struct Glaze {
  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }

  static auto read(std::string_view wire) -> PlainDoc {
    return decode_glaze(wire);
  }

  static auto make_buffer() -> std::string { return {}; }

  static void write(const PlainDoc& doc, std::string& out) {
    encode_glaze(doc, out);
  }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

}  // namespace hosq_bench::bson_typed_record_array
