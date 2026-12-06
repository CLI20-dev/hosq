#pragma once

#include <glaze/msgpack.hpp>
#include <string>
#include <string_view>

#include "../fixture.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"

namespace review {

struct Msgpack {
  static constexpr std::string_view kName = "msgpack";
  static constexpr std::string_view kExtension = "msgpack";
  static constexpr bool kRequireCompleteFrame = true;
  using GlazeArray = Integers;

  static auto ReadHosq(HosqDoc& doc, const std::string& input) {
    return hosq::decode_document_into<hosq::msgpack::Reader<>>(doc, input);
  }

  static bool WriteHosq(const HosqDoc& doc, std::string& output) {
    hosq::msgpack::Writer<> writer(output);
    return hosq::encode_into(doc, writer);
  }

  static auto ReadGlaze(Plain<>& doc, const std::string& input) {
    return glz::read_msgpack(doc, input);
  }

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_msgpack(doc, output);
  }
};

}  // namespace review
