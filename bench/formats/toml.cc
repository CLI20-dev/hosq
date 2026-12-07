#include <glaze/toml.hpp>

#include "glaze.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "suite.hh"
#include "toml_read_cases.hh"
#include "verify/tomlplusplus.hh"
#include "write/toml/tomlplusplus.hh"

namespace hosq_bench {

using Reference = toml_bench::TomlPlusPlusReader;
using ReferenceWriter = toml_bench::TomlPlusPlusWriter;
using Typed = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::TOML, PlainDoc>;
using Generic = GlazeCodec<glz::TOML, glz::generic_u64>;

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "toml", read_toml::cases, [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "toml++");
      });
}
