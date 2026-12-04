#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"
#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_hosq(std::string_view input) -> HosqDoc {
  HosqDoc doc;
  if (hosq::parse<hosq::msgpack::Reader<>>(doc, input)) std::abort();
  return doc;
}

inline auto encode_hosq(const HosqDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  hosq::msgpack::Writer<> writer(out);
  if (!hosq::encode_into(doc, writer)) std::abort();
  return out.size();
}

struct NativeHosq {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> HosqDoc {
    return make_hosq_doc(doc);
  }

  static auto read(std::string_view wire) -> HosqDoc {
    return decode_hosq(wire);
  }

  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string out;
    if (reserve != 0) out.reserve(reserve);
    return out;
  }

  static void write(const HosqDoc& doc, std::string& out) {
    encode_hosq(doc, out);
  }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

}  // namespace hosq_bench::typed_record_array
