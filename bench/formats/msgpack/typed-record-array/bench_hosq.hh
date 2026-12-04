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

}  // namespace hosq_bench::typed_record_array
