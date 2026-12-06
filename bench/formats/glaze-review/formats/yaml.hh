#pragma once

#include <glaze/yaml.hpp>
#include <string>
#include <string_view>

#include "../fixture.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"

namespace review {

struct Yaml {
  static constexpr std::string_view kName = "yaml";
  static constexpr std::string_view kExtension = "yaml";
  static constexpr bool kRequireCompleteFrame = false;
  using GlazeArray = Integers;

  static auto ReadHosq(HosqDoc& doc, const std::string& input) {
    return hosq::decode_document_into<hosq::yaml::Reader<>>(doc, input);
  }

  static bool WriteHosq(const HosqDoc& doc, std::string& output) {
    hosq::yaml::Writer<> writer(output);
    return hosq::encode_into(doc, writer);
  }

  static auto ReadGlaze(Plain<>& doc, const std::string& input) {
    return glz::read_yaml(doc, input);
  }

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_yaml(doc, output);
  }
};

}  // namespace review
