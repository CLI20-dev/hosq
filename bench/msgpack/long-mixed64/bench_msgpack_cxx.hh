#pragma once

#include <type_traits>  // msgpack-cxx 7 uses std::remove_volatile in its public headers.

#include "verify/msgpack_cxx.hh"
#include "workloads/run.hh"
#include "write/msgpack/msgpack_cxx.hh"

namespace hosq_bench::msgpack_cases::long_mixed64 {

using Reference = msgpack_bench::MsgpackCxxReader;
using ReferenceWriter = msgpack_bench::MsgpackCxxWriter;

}  // namespace hosq_bench::msgpack_cases::long_mixed64
