#pragma once

#include <glaze/toml.hpp>
#include <string>
#include <string_view>

#include "../fixture.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"

namespace review {

struct Toml {
  static constexpr std::string_view kName = "toml";
  static constexpr std::string_view kExtension = "toml";
  static constexpr bool kRequireCompleteFrame = false;
  using GlazeArray = Integers;

  static auto ReadHosq(HosqDoc& doc, const std::string& input) {
    return hosq::decode_document_into<hosq::toml::Reader<>>(doc, input);
  }

  static bool WriteHosq(const HosqDoc& doc, std::string& output) {
    hosq::toml::Writer<> writer(output);
    return hosq::encode_into(doc, writer);
  }

  static auto ReadGlaze(Plain<>& doc, const std::string& input) {
    return glz::read_toml(doc, input);
  }

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_toml(doc, output);
  }
};

}  // namespace review
