#pragma once

#include <concepts>
#include <glaze/json.hpp>

#include "glaze.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "suite.hh"
#include "verify/nlohmann.hh"
#include "workloads/glaze.hh"
#include "workloads/native/json.hh"
#include "write/json/nlohmann.hh"
#include "yyjson.hh"

namespace hosq_bench::json_cases {

using Reference = json_bench::NlohmannReader;
using ReferenceWriter = json_bench::NlohmannWriter;
using Typed = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::JSON, PlainDoc>;
using Generic = GlazeCodec<glz::JSON, glz::generic_u64>;

using TrustedWriter =
    hosq::json::Writer<hosq::json::WriterOptions{.check_utf8 = false}>;

using namespace hosq_bench::workloads;

}  // namespace hosq_bench::json_cases
