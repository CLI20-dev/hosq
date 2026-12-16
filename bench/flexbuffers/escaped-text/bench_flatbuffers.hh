#pragma once

#include "verify/flatbuffers.hh"
#include "workloads/run.hh"
#include "write/flexbuffers/flatbuffers.hh"

namespace hosq_bench::flexbuffers_cases::escaped_text {

using Reference = flexbuffers_bench::FlatBuffersReader;
using ReferenceWriter = flexbuffers_bench::FlatBuffersWriter;

}  // namespace hosq_bench::flexbuffers_cases::escaped_text
