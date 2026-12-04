#pragma once

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/flexbuffers/reader.hh"
#include "hosq/flexbuffers/writer.hh"
#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_hosq(std::string_view wire) -> HosqDoc {
  HosqDoc out;
  if (auto err = hosq::decode_into<hosq::flexbuffers::Reader<>>(out, wire)) {
    std::cerr << "HOSQ FlexBuffers decode failed: " << err.detail << "\n";
    std::abort();
  }
  return out;
}

inline auto encode_hosq(const HosqDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  hosq::flexbuffers::Writer<> writer(out);
  if (!hosq::encode_into(doc, writer)) {
    std::cerr << "HOSQ FlexBuffers encode failed: " << writer.error().detail
              << "\n";
    std::abort();
  }
  return out.size();
}

struct Hosq {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& plain) -> HosqDoc {
    return make_hosq_doc(plain);
  }

  static auto read(std::string_view wire) -> HosqDoc {
    return decode_hosq(wire);
  }

  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string output;
    output.reserve(reserve);
    return output;
  }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }

  static void write(const HosqDoc& doc, std::string& output) {
    encode_hosq(doc, output);
  }
};

}  // namespace hosq_bench::typed_record_array
