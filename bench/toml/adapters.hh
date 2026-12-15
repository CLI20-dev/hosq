#pragma once

#include <glaze/toml.hpp>

#include "glaze.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "suite.hh"
#include "verify/tomlplusplus.hh"
#include "workloads/glaze.hh"
#include "workloads/native/toml.hh"
#include "write/toml/tomlplusplus.hh"

namespace hosq_bench::toml_cases {

using Reference = toml_bench::TomlPlusPlusReader;
using ReferenceWriter = toml_bench::TomlPlusPlusWriter;
using Typed = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::TOML, PlainDoc>;
using Generic = GlazeCodec<glz::TOML, glz::generic_u64>;

using TrustedReader =
    hosq::toml::Reader<hosq::toml::ParseOption().check_utf8(false)>;

using TrustedWriter =
    hosq::toml::Writer<hosq::toml::WriterOptions{.check_utf8 = false}>;

using namespace hosq_bench::workloads;

}  // namespace hosq_bench::toml_cases
