#include <glaze/yaml.hpp>

#include "glaze.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"
#include "suite.hh"
#include "verify/rapidyaml.hh"
#include "write/yaml/rapidyaml.hh"
#include "yaml_read_cases.hh"

namespace hosq_bench {

using Reference = yaml_bench::RapidYamlReader;
using ReferenceWriter = yaml_bench::RapidYamlWriter;
using Typed = HosqCodec<hosq::yaml::Reader<>, hosq::yaml::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::yaml::Reader<>, hosq::yaml::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::YAML, PlainDoc>;
using Generic = GlazeCodec<glz::YAML, glz::generic_u64>;

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "yaml", read_yaml::cases, [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "rapidyaml");
      });
}
