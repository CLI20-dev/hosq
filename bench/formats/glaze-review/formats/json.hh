#pragma once

#include <glaze/json.hpp>
#include <string>
#include <string_view>

#include "../fixture.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"

namespace review {

struct JsonReadOpts : glz::opts {
  bool validate_trailing_whitespace = true;
};

struct Json {
  static constexpr std::string_view kName = "json";
  static constexpr std::string_view kExtension = "json";
  static constexpr bool kRequireCompleteFrame = false;
  using GlazeArray = Integers;

  static auto ReadHosq(HosqDoc& doc, const std::string& input) {
    return hosq::decode_document_into<hosq::json::Reader<>>(doc, input);
  }

  static bool WriteHosq(const HosqDoc& doc, std::string& output) {
    hosq::json::Writer<> writer(output);
    return hosq::encode_into(doc, writer);
  }

  static auto ReadGlaze(Plain<>& doc, const std::string& input) {
    return glz::read<JsonReadOpts{}>(doc, input);
  }

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_json(doc, output);
  }
};

}  // namespace review
