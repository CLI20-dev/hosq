#pragma once

#include "verify/libcbor.hh"
#include "workloads/run.hh"
#include "write/cbor/libcbor.hh"

namespace hosq_bench::cbor_cases::escaped_text {

using Reference = cbor_bench::LibcborReader;
using ReferenceWriter = cbor_bench::LibcborWriter;

}  // namespace hosq_bench::cbor_cases::escaped_text
