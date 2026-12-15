#pragma once

#include <glaze/yaml.hpp>

#include "glaze.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"
#include "suite.hh"
#include "verify/rapidyaml.hh"
#include "workloads/glaze.hh"
#include "workloads/native/yaml.hh"
#include "workloads/yaml_fixture.hh"
#include "write/yaml/rapidyaml.hh"

namespace hosq_bench::yaml_cases {

using Reference = yaml_bench::RapidYamlReader;
using ReferenceWriter = yaml_bench::RapidYamlWriter;
using Typed = HosqCodec<hosq::yaml::Reader<>, hosq::yaml::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::yaml::Reader<>, hosq::yaml::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::YAML, PlainDoc>;
using Generic = GlazeCodec<glz::YAML, glz::generic_u64>;

using TrustedReader =
    hosq::yaml::Reader<hosq::yaml::ParseOption().check_utf8(false)>;

using TrustedWriter =
    hosq::yaml::Writer<hosq::yaml::WriterOptions{.check_utf8 = false}>;

using namespace hosq_bench::workloads;

}  // namespace hosq_bench::yaml_cases
