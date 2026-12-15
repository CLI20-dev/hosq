#pragma once

#include <glaze/msgpack.hpp>

#include "glaze.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "suite.hh"
#include "verify/msgpack_cxx.hh"
#include "workloads/glaze.hh"
#include "workloads/native/msgpack.hh"
#include "write/msgpack/msgpack_cxx.hh"

namespace hosq_bench::msgpack_cases {

using Reference = msgpack_bench::MsgpackCxxReader;
using ReferenceWriter = msgpack_bench::MsgpackCxxWriter;
using Typed =
    HosqCodec<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>, HosqDoc>;
using Dom =
    HosqCodec<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::MSGPACK, PlainDoc>;
using Generic = GlazeCodec<glz::MSGPACK, glz::generic_u64>;

using TrustedReader =
    hosq::msgpack::Reader<hosq::msgpack::ParseOption().check_utf8(false)>;

using TrustedWriter =
    hosq::msgpack::Writer<hosq::msgpack::WriterOptions{.check_utf8 = false}>;

using namespace hosq_bench::workloads;

}  // namespace hosq_bench::msgpack_cases
