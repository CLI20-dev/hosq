#include <benchmark/benchmark.h>

#include "bench_flatbuffers.hh"
#include "bench_hosq.hh"

namespace hosq_bench::flexbuffers_cases::translation_map {

using namespace hosq_bench::workloads;

template <class Codec>
void bench_read(benchmark::State& state, const DocumentInput& input) {
  if (!verify_read<Codec>(input)) {
    state.SkipWithError("read result differs from canonical JSON");
    return;
  }

  for (auto _ : state) {
    auto result = Codec::read_target(input.wire);
    benchmark::DoNotOptimize(result);
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(input.wire.size()));
}

template <class Codec>
void bench_write(benchmark::State& state, const DocumentInput& input) {
  const auto model = prepare_write<Codec>(input.wire, input);
  const auto size = verify_write<Codec, Codec>(model, input);
  if (!size) {
    state.SkipWithError("serialized document differs from expected values");
    return;
  }

  for (auto _ : state) {
    auto out = Codec::make_buffer();
    Codec::write_target(model, out);
    benchmark::DoNotOptimize(Codec::bytes(out).data());
    benchmark::ClobberMemory();
  }
  state.SetBytesProcessed(state.iterations() * *size);
}

void register_case(InputOrder order) {
  const std::string name = "translation-map";
  const auto input =
      load<HosqTyped::Writer, NativeFlex>(name, "flexbuffers", order);
  const auto add = [&](const char* label, auto operation) {
    benchmark::RegisterBenchmark((name + label).c_str(),
                                 [input, operation](benchmark::State& state) {
                                   operation(state, *input);
                                 })
        ->Unit(benchmark::kMicrosecond);
  };
  add("/read-fresh/hosq", bench_read<HosqTyped>);
  add("/read-fresh/hosq-trusted", bench_read<TypedReadWithoutUtf8Check>);
  add("/read-fresh/hosq-dom", bench_read<HosqDom>);
  add("/read-fresh/hosq-dom-trusted", bench_read<DomReadWithoutUtf8Check>);
  add("/write-fresh/hosq-write-trusted",
      bench_write<TypedWriteWithoutUtf8Check>);
  add("/write-fresh/hosq", bench_write<HosqTyped>);
  add("/write-fresh/hosq-dom-write-trusted",
      bench_write<DomWriteWithoutUtf8Check>);
  add("/write-fresh/hosq-dom", bench_write<HosqDom>);
  add("/read-fresh/flatbuffers", bench_read<NativeFlex>);
  add("/write-fresh/flatbuffers", bench_write<NativeFlex>);
}

}  // namespace hosq_bench::flexbuffers_cases::translation_map

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv,
      {hosq_bench::flexbuffers_cases::translation_map::register_case});
}
#endif
