#pragma once

#include <nlohmann/json.hpp>

#include "verify/nlohmann.hh"
#include "workloads/run.hh"
#include "write/json/nlohmann.hh"

namespace hosq_bench::json_cases::mixed_types {

using Reference = json_bench::NlohmannReader;
using ReferenceWriter = json_bench::NlohmannWriter;

}  // namespace hosq_bench::json_cases::mixed_types
