#pragma once

#include <cstddef>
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

struct NativeHosq {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> HosqDoc { return make_hosq_doc(doc); }
  static auto read(std::string_view input) -> HosqDoc { return decode_hosq(input); }
  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string output;
    output.reserve(reserve);
    return output;
  }
  static void write(const HosqDoc& doc, std::string& output) {
    output.clear();
    encode_hosq(doc, output);
  }
  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::yaml_typed_record_array
