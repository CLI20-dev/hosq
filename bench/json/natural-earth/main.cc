#include <benchmark/benchmark.h>

#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_nlohmann.hh"
#include "bench_yyjson.hh"
#include "bench_simdjson.hh"

namespace hosq_bench::json_cases::natural_earth {

using namespace hosq_bench::workloads;

template <class Codec>
void read(benchmark::State& state, const DocumentInput& input) {
  {
    const auto sample = Codec::read(input.wire);
    if (Codec::semantic(sample) != input.expected) {
      state.SkipWithError("read result differs from canonical JSON");
      return;
    }
  }
  for (auto _ : state) {
    auto result = Codec::read(input.wire);
    benchmark::DoNotOptimize(result);
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(input.wire.size()));
}

template <class Codec>
void write(benchmark::State& state, const DocumentInput& input) {
  const auto model = [&] {
    if constexpr (requires { Codec::prepare(input); })
      return Codec::prepare(input);
    else
      return Codec::read(input.wire);
  }();
  std::int64_t size;
  {
    auto sample = Codec::make_buffer();
    Codec::write(model, sample);
    const auto bytes = Codec::bytes(sample);
    if (NativeJson::semantic(NativeJson::read(bytes)) != input.expected) {
      state.SkipWithError("serialized document differs from expected values");
      return;
    }
    size = static_cast<std::int64_t>(bytes.size());
  }
  for (auto _ : state) {
    auto out = Codec::make_buffer();
    Codec::write(model, out);
    benchmark::DoNotOptimize(Codec::bytes(out).data());
    benchmark::ClobberMemory();
  }
  state.SetBytesProcessed(state.iterations() * size);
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
  add("/read-fresh/hosq", read<HosqTyped>);
  add("/read-fresh/hosq-trusted", read<TrustedTyped>);
  add("/read-fresh/hosq-dom", read<HosqDom>);
  add("/read-fresh/hosq-dom-trusted", read<TrustedDom>);
  add("/write-fresh/hosq", write<HosqTyped>);
  add("/write-fresh/hosq-write-trusted", write<TrustedTypedWrite>);
  add("/write-fresh/hosq-dom", write<HosqDom>);
  add("/write-fresh/hosq-dom-write-trusted", write<TrustedDomWrite>);
  add("/read-fresh/glaze", read<GlazeTyped>);
  add("/write-fresh/glaze", write<GlazeTyped>);
  add("/read-fresh/glaze-generic", read<GlazeGeneric>);
  add("/write-fresh/glaze-generic", write<GlazeGeneric>);
  add("/read-fresh/yyjson-typed", read<yytyped::Model<NaturalEarth>>);
  add("/read-fresh/yyjson", read<YyjsonCodec>);
  add("/write-fresh/yyjson", write<YyjsonCodec>);
  add("/read-fresh/nlohmann-json", read<NativeJson>);
  add("/write-fresh/nlohmann-json", write<NativeJson>);
  add("/read-fresh/simdjson-copy", read<Simdjson>);
}

}  // namespace hosq_bench::json_cases::natural_earth

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv, {hosq_bench::json_cases::natural_earth::register_case});
}
#endif
