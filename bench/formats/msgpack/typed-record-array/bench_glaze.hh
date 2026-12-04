#pragma once

#include <glaze/msgpack.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_glaze(std::string_view input) -> PlainDoc {
  PlainDoc doc;
  if (glz::read_msgpack(doc, input)) {
    std::cerr << "Glaze msgpack decode failed\n";
    std::abort();
  }
  return doc;
}

inline auto encode_glaze(const PlainDoc& doc, std::string& out)
    -> std::size_t {
  out.clear();
  if (glz::write_msgpack(doc, out)) {
    std::cerr << "Glaze msgpack encode failed\n";
    std::abort();
  }
  return out.size();
}

}  // namespace hosq_bench::typed_record_array
