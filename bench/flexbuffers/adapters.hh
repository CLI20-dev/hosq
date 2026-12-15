#pragma once

#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "suite.hh"
#include "verify/flatbuffers.hh"
#include "workloads/native/flexbuffers.hh"
#include "write/flexbuffers/flatbuffers.hh"

namespace hosq_bench::flexbuffers_cases {

using Reference = flexbuffers_bench::FlatBuffersReader;
using ReferenceWriter = flexbuffers_bench::FlatBuffersWriter;
using Typed =
    HosqCodec<hosq::flexbuffers::Reader<>, hosq::flexbuffers::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::flexbuffers::Reader<>, hosq::flexbuffers::Writer<>,
                      hosq::Dom>;

using TrustedReader =
    hosq::flexbuffers::Reader<hosq::flexbuffers::ParseOption().check_utf8(
        false)>;

using TrustedWriter = hosq::flexbuffers::Writer<hosq::flexbuffers::WriterOptions{
    .check_utf8 = false}>;

using namespace hosq_bench::workloads;

}  // namespace hosq_bench::flexbuffers_cases
