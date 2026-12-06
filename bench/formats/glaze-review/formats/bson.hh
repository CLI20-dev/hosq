#pragma once

#include <glaze/bson.hpp>
#include <string>
#include <string_view>

#include "../fixture.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"

namespace review {

struct Bson {
  static constexpr std::string_view kName = "bson";
  static constexpr std::string_view kExtension = "bson";
  static constexpr bool kRequireCompleteFrame = true;
  using GlazeArray = Integers;

  static auto ReadHosq(HosqDoc& doc, const std::string& input) {
    return hosq::decode_document_into<hosq::bson::Reader<>>(doc, input);
  }

  static bool WriteHosq(const HosqDoc& doc, std::string& output) {
    hosq::bson::Writer<> writer(output);
    return hosq::encode_into(doc, writer);
  }

  static auto ReadGlaze(Plain<>& doc, const std::string& input) {
    return glz::read_bson(doc, input);
  }

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_bson(doc, output);
  }
};

}  // namespace review
