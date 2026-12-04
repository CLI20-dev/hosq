#pragma once

#include <cstdlib>
#include <string>
#include <string_view>

#include "hosq/yaml/reader.hh"
#include "hosq/yaml/writer.hh"
#include "workload.hh"

namespace hosq_bench::yaml_typed_record_array {

inline auto decode_hosq(std::string_view input) -> HosqDoc {
  HosqDoc doc;
  if (hosq::parse<hosq::yaml::Reader<>>(doc, input)) std::abort();
  return doc;
}

inline void encode_hosq(const HosqDoc& doc, std::string& output) {
  hosq::yaml::Writer<> writer(output);
  if (!hosq::encode_into(doc, writer)) std::abort();
}

}  // namespace hosq_bench::yaml_typed_record_array
