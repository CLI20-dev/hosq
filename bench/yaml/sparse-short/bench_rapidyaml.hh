#pragma once

#include <ryml.hpp>
#include <ryml_std.hpp>

#include "verify/rapidyaml.hh"
#include "workloads/run.hh"
#include "write/yaml/rapidyaml.hh"

namespace hosq_bench::yaml_cases::sparse_short {

using Reference = yaml_bench::RapidYamlReader;
using ReferenceWriter = yaml_bench::RapidYamlWriter;

}  // namespace hosq_bench::yaml_cases::sparse_short
