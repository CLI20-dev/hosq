#pragma once

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

#include <glaze/bson.hpp>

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

}  // namespace hosq_bench::bson_typed_record_array
