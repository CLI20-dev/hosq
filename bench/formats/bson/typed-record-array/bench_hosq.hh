#pragma once

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "workload.hh"

namespace hosq_bench::bson_typed_record_array {

inline auto decode_hosq(std::string_view wire) -> HosqDoc {
  HosqDoc out;
  if (auto err = hosq::decode_into<hosq::bson::Reader<>>(out, wire)) {
    std::cerr << "HOSQ BSON decode failed: " << err.detail << "\n";
    std::abort();
  }
  return out;
}

inline auto encode_hosq(const HosqDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  hosq::bson::Writer<> writer(out);
  if (!hosq::encode_into(doc, writer)) {
    std::cerr << "HOSQ BSON encode failed: " << writer.error().detail << "\n";
    std::abort();
  }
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

}  // namespace hosq_bench::bson_typed_record_array
