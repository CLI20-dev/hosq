#pragma once

#include <cstdlib>
#include <glaze/msgpack.hpp>
#include <iostream>
#include <string>
#include <string_view>

#include "input.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_glaze(std::string_view input) -> PlainDoc {
  PlainDoc doc;
  if (glz::read_msgpack(doc, input)) {
    std::cerr << "Glaze msgpack decode failed\n";
    std::abort();
  }
  return doc;
}

inline auto encode_glaze(const PlainDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  if (glz::write_msgpack(doc, out)) {
    std::cerr << "Glaze msgpack encode failed\n";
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

}  // namespace hosq_bench::typed_record_array
