#pragma once

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"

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


}  // namespace hosq_bench::bson_typed_record_array
