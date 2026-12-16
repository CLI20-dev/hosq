#include "bench_flatbuffers.hh"
#include "bench_hosq.hh"
#include "case.hh"
#include "workloads/load_document.hh"

namespace hosq_bench::flexbuffers_cases::translation_map {

void register_case(InputOrder order) {
  const std::string name = "translation-map";
  const auto input =
      workloads::load_document<HosqTyped::Writer, NativeFlex>(name, "flexbuffers", order);
  Case<NativeFlex> suite{name, input};

  suite.read<HosqTyped>("hosq");
  suite.read<TypedReadWithoutUtf8Check>("hosq-trusted");
  suite.read<HosqDom>("hosq-dom");
  suite.read<DomReadWithoutUtf8Check>("hosq-dom-trusted");
  suite.write<TypedWriteWithoutUtf8Check>("hosq-write-trusted");
  suite.write<HosqTyped>("hosq");
  suite.write<DomWriteWithoutUtf8Check>("hosq-dom-write-trusted");
  suite.write<HosqDom>("hosq-dom");
  suite.read<NativeFlex>("flatbuffers");
  suite.write<NativeFlex>("flatbuffers");
}

}  // namespace hosq_bench::flexbuffers_cases::translation_map

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(argc, argv,
                               {hosq_bench::flexbuffers_cases::translation_map::register_case});
}
#endif
