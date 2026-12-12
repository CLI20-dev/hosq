#include "workloads/native/toml.hh"

#include <glaze/toml.hpp>

#include "glaze.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "suite.hh"
#include "toml_read_cases.hh"
#include "verify/tomlplusplus.hh"
#include "workloads/glaze.hh"
#include "workloads/schemas.hh"
#include "write/toml/tomlplusplus.hh"

namespace hosq_bench {

using Reference = toml_bench::TomlPlusPlusReader;
using ReferenceWriter = toml_bench::TomlPlusPlusWriter;
using Typed = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, hosq::Dom<>>;
using GlazeTyped = GlazeCodec<glz::TOML, PlainDoc>;
using Generic = GlazeCodec<glz::TOML, glz::generic_u64>;

namespace workloads {

template <class Fields, class Plain>
void register_case(const std::string& name, std::optional<std::uint32_t> seed) {
  using R = hosq::toml::Reader<>;
  using W = hosq::toml::Writer<>;
  const auto input = load<W>(name, "toml", seed);
  measure<HosqModel<R, W, Fields>, NativeToml>(input, name, "hosq");
  measure<HosqModel<R, W, hosq::Dom<>>, NativeToml>(input, name, "hosq-dom");
  measure<GlazeModel<glz::TOML, Plain>, NativeToml>(input, name, "glaze");
  measure<GlazeModel<glz::TOML, glz::generic_u64>, NativeToml>(input, name,
                                                               "glaze-generic");
  measure<NativeToml, NativeToml>(input, name, "toml++");
}

}  // namespace workloads

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "toml", read_toml::cases,
      [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "toml++");
      },
      [](std::optional<std::uint32_t> seed) {
        workloads::for_each_schema(
            [&]<class Fields, class Plain>(const char* name) {
              workloads::register_case<Fields, Plain>(name, seed);
            });
      });
}
