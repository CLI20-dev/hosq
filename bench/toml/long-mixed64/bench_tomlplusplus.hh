#pragma once

#include <sstream>
#include <toml++/toml.hpp>

#include "verify/tomlplusplus.hh"
#include "workloads/run.hh"
#include "write/toml/tomlplusplus.hh"

namespace hosq_bench::toml_cases::long_mixed64 {

using Reference = toml_bench::TomlPlusPlusReader;
using ReferenceWriter = toml_bench::TomlPlusPlusWriter;

}  // namespace hosq_bench::toml_cases::long_mixed64
