#include <benchmark/benchmark.h>

#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_nlohmann.hh"
#include "bench_simdjson.hh"
#include "bench_yyjson.hh"

namespace hosq_bench::json_cases::natural_earth {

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
  const std::string name = "natural-earth";
  const auto input = load<HosqTyped::Writer, NativeJson>(name, "json", order);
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
  add("/write-fresh/hosq", bench_write<HosqTyped>);
  add("/write-fresh/hosq-write-trusted",
      bench_write<TypedWriteWithoutUtf8Check>);
  add("/write-fresh/hosq-dom", bench_write<HosqDom>);
  add("/write-fresh/hosq-dom-write-trusted",
      bench_write<DomWriteWithoutUtf8Check>);
  add("/read-fresh/glaze", bench_read<GlazeTyped>);
  add("/write-fresh/glaze", bench_write<GlazeTyped>);
  add("/read-fresh/glaze-generic", bench_read<GlazeGeneric>);
  add("/write-fresh/glaze-generic", bench_write<GlazeGeneric>);
  add("/read-fresh/yyjson-typed", bench_read<yytyped::Model<NaturalEarth>>);
  add("/read-fresh/yyjson", bench_read<YyjsonCodec>);
  add("/write-fresh/yyjson", bench_write<YyjsonCodec>);
  add("/read-fresh/nlohmann-json", bench_read<NativeJson>);
  add("/write-fresh/nlohmann-json", bench_write<NativeJson>);
  add("/read-fresh/simdjson-copy", bench_read<Simdjson>);
}

}  // namespace hosq_bench::json_cases::natural_earth

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv, {hosq_bench::json_cases::natural_earth::register_case});
}
#endif
