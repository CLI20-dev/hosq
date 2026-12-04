#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/cbor/reader.hh"
#include "hosq/cbor/writer.hh"
#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_hosq(std::string_view wire) -> HosqDoc {
  HosqDoc out;
  if (auto err = hosq::decode_into<hosq::cbor::Reader<>>(out, wire)) {
    std::cerr << "HOSQ CBOR decode failed: " << err.detail << "\n";
    std::abort();
  }
  return out;
}

inline auto encode_hosq(const HosqDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  hosq::cbor::Writer<> writer(out);
  if (!hosq::encode_into(doc, writer)) {
    std::cerr << "HOSQ CBOR encode failed: " << writer.error().detail << "\n";
    std::abort();
  }
  return out.size();
}

}  // namespace hosq_bench::typed_record_array
