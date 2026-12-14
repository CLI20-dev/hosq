#include "workloads/native/json.hh"

#include <concepts>
#include <glaze/json.hpp>

#include "glaze.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "json_read_cases.hh"
#include "suite.hh"
#include "verify/nlohmann.hh"
#include "workloads/geonames.hh"
#include "workloads/glaze.hh"
#include "workloads/natural-earth.hh"
#include "workloads/schemas.hh"
#include "workloads/yyjson_typed.hh"
#include "write/json/nlohmann.hh"
#include "yyjson.hh"

namespace hosq_bench {

using Reference = json_bench::NlohmannReader;
using ReferenceWriter = json_bench::NlohmannWriter;
using Typed = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::JSON, PlainDoc>;
using Generic = GlazeCodec<glz::JSON, glz::generic_u64>;

using TrustedWriter =
    hosq::json::Writer<hosq::json::disable<hosq::json::check_utf8>>;

namespace workloads {

template <class Fields, class Plain>
void register_case(const std::string& name, std::optional<std::uint32_t> seed) {
  using R = hosq::json::Reader<>;
  using W = hosq::json::Writer<>;
  const auto input = load<W>(name, "json", seed);
  measure<HosqModel<R, W, Fields>, NativeJson>(input, name, "hosq");
  measure_write<HosqModel<R, TrustedWriter, Fields>, NativeJson>(
      input, name, "hosq-write-trusted");
  measure<HosqModel<R, W, hosq::Dom>, NativeJson>(input, name, "hosq-dom");
  measure_write<HosqModel<R, TrustedWriter, hosq::Dom>, NativeJson>(
      input, name, "hosq-dom-write-trusted");
  measure<GlazeModel<glz::JSON, Plain>, NativeJson>(input, name, "glaze");
  measure<GlazeModel<glz::JSON, glz::generic_u64>, NativeJson>(input, name,
                                                               "glaze-generic");
  if constexpr (std::same_as<Plain, NaturalEarth> ||
                std::same_as<Plain, Geonames>)
    measure_read<yytyped::Model<Plain>>(input, name, "yyjson-typed");
  measure<YyjsonModel, NativeJson>(input, name, "yyjson");
  measure<NativeJson, NativeJson>(input, name, "nlohmann-json");
}

}  // namespace workloads

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "json", read_json::cases,
      [](const auto& input) {
        register_write<HosqCodec<hosq::json::Reader<>, TrustedWriter, HosqDoc>,
                       Reference>(input, "hosq-write-trusted");
        register_write<HosqCodec<hosq::json::Reader<>, TrustedWriter, hosq::Dom>,
                       Reference>(input, "hosq-dom-write-trusted");
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<YyjsonCodec, Reference>(input, "yyjson");
        register_write<ReferenceWriter, Reference>(input, "nlohmann-json");
      },
      [](std::optional<std::uint32_t> seed) {
        workloads::for_each_schema(
            [&]<class Fields, class Plain>(const char* name) {
              workloads::register_case<Fields, Plain>(name, seed);
            });
        workloads::register_case<workloads::NaturalEarthFields,
                                 workloads::NaturalEarth>("natural-earth", seed);
        workloads::register_case<workloads::GeonamesFields, workloads::Geonames>(
            "geonames", seed);
      });
}
