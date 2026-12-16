#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_nlohmann.hh"
#include "bench_simdjson.hh"
#include "bench_yyjson.hh"
#include "case.hh"
#include "workloads/load_document.hh"

namespace hosq_bench::json_cases::translation_map {

void register_case(InputOrder order) {
  const std::string name = "translation-map";
  const auto input = workloads::load_document<HosqTyped::Writer, NativeJson>(name, "json", order);
  Case<NativeJson> suite{name, input};

  suite.read<HosqTyped>("hosq");
  suite.read<TypedReadWithoutUtf8Check>("hosq-trusted");
  suite.read<HosqDom>("hosq-dom");
  suite.read<DomReadWithoutUtf8Check>("hosq-dom-trusted");
  suite.write<HosqTyped>("hosq");
  suite.write<TypedWriteWithoutUtf8Check>("hosq-write-trusted");
  suite.write<HosqDom>("hosq-dom");
  suite.write<DomWriteWithoutUtf8Check>("hosq-dom-write-trusted");
  suite.read<GlazeTyped>("glaze");
  suite.write<GlazeTyped>("glaze");
  suite.read<GlazeGeneric>("glaze-generic");
  suite.write<GlazeGeneric>("glaze-generic");
  suite.read<YyjsonCodec>("yyjson");
  suite.write<YyjsonCodec>("yyjson");
  suite.read<NativeJson>("nlohmann-json");
  suite.write<NativeJson>("nlohmann-json");
  suite.read<Simdjson>("simdjson-copy");
}

}  // namespace hosq_bench::json_cases::translation_map

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(argc, argv, {hosq_bench::json_cases::translation_map::register_case});
}
#endif
