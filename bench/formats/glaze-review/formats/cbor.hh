#pragma once

#include <glaze/cbor.hpp>
#include <string>
#include <string_view>

#include "../fixture.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"

namespace review {

// Keeps the same owned vector representation. Hiding data() is necessary
// for Glaze's writer to emit ordinary CBOR arrays instead of RFC 8746 tags.
class OrdinaryCborArray {
 public:
  using value_type = Int;

  auto begin() { return items_.begin(); }

  auto end() { return items_.end(); }

  auto begin() const { return items_.begin(); }

  auto end() const { return items_.end(); }

  auto size() const { return items_.size(); }

  auto operator[](std::size_t i) -> Int& { return items_[i]; }

  void resize(std::size_t n) { items_.resize(n); }

  void push_back(Int x) { items_.push_back(x); }

  void assign(const Integers& a) { items_ = a; }

 private:
  Integers items_;
};

struct Cbor {
  static constexpr std::string_view kName = "cbor";
  static constexpr std::string_view kExtension = "cbor";
  static constexpr bool kRequireCompleteFrame = true;
  using GlazeArray = OrdinaryCborArray;

  static auto ReadHosq(HosqDoc& doc, const std::string& input) {
    return hosq::decode_document_into<hosq::cbor::Reader<>>(doc, input);
  }

  static bool WriteHosq(const HosqDoc& doc, std::string& output) {
    hosq::cbor::Writer<> writer(output);
    return hosq::encode_into(doc, writer);
  }

  static auto ReadGlaze(Plain<>& doc, const std::string& input) {
    return glz::read_cbor(doc, input);
  }

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_cbor(doc, output);
  }
};

// Use the stock std::vector writer to measure Glaze's default RFC 8746
// encoding. Both cases intentionally read the same ordinary-array input.
struct CborPacked : Cbor {
  static constexpr std::string_view kName = "cbor-packed";
  using GlazeArray = Integers;

  static auto WriteGlaze(const Plain<GlazeArray>& doc, std::string& output) {
    return glz::write_cbor(doc, output);
  }
};

}  // namespace review
