#pragma once

#include <glaze/bson.hpp>

#include "glaze.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "suite.hh"
#include "verify/libbson.hh"
#include "workloads/glaze.hh"
#include "workloads/native/bson.hh"
#include "write/bson/libbson.hh"

namespace hosq_bench::bson_cases {

using Reference = bson_bench::LibbsonReader;
using ReferenceWriter = bson_bench::LibbsonWriter;
using Typed = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::BSON, PlainDoc>;

using TrustedReader =
    hosq::bson::Reader<hosq::bson::ParseOption().check_utf8(false)>;

using TrustedWriter =
    hosq::bson::Writer<hosq::bson::WriterOptions{.check_utf8 = false}>;

using namespace hosq_bench::workloads;

// BSON_VALIDATE_NONE still checks keys. Include string values for the DOM
// comparison, while allowing embedded NULs in length-prefixed UTF-8 values.
struct Utf8Bson : NativeBson {
  static auto read(std::string_view wire) -> bson_bench::BsonView {
    return bson_bench::BsonView(wire, true);
  }
};

}  // namespace hosq_bench::bson_cases
