#include <benchmark/benchmark.h>

#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_nlohmann.hh"
#include "bench_yyjson.hh"
#include "bench_simdjson.hh"
#include "profile.hh"

namespace hosq_bench::json_cases::long_unicode {

template <class Codec, class Verify = Reference>
void read(benchmark::State& state, const Input& input) {
  if (!verify_read<Codec, Verify>(input)) {
    state.SkipWithError("decoded document differs from expected records");
    return;
  }
  for (auto _ : state) {
    auto result = Codec::read(input.wire);
    benchmark::DoNotOptimize(result);
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(input.wire.size()));
}

template <class Codec>
void write(benchmark::State& state, const Input& input) {
  const auto model = [&] {
    if constexpr (requires { Codec::prepare(input.plain); })
      return Codec::prepare(input.plain);
    else
      return Codec::read(input.wire);
  }();
  std::int64_t size;
  {
    auto sample = Codec::make_buffer();
    Codec::write(model, sample);
    const auto bytes = Codec::bytes(sample);
    if (Reference::records(Reference::read(bytes)) != input.plain) {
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
  const std::string name = "long-unicode";
  const auto input =
      load_profile<HosqTyped::Writer, Reference>(name, "json", order);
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
  add("/read-fresh/glaze", read<GlazeTyped>);
  add("/read-fresh/glaze-generic", read<GlazeGeneric>);
  add("/read-fresh/yyjson", read<YyjsonCodec>);
  add("/read-fresh/nlohmann-json", read<Reference>);
  add("/write-fresh/hosq-write-trusted", write<TrustedTypedWrite>);
  add("/write-fresh/hosq-dom-write-trusted", write<TrustedDomWrite>);
  add("/write-fresh/hosq", write<HosqTyped>);
  add("/write-fresh/hosq-dom", write<HosqDom>);
  add("/write-fresh/glaze", write<GlazeTyped>);
  add("/write-fresh/glaze-generic", write<GlazeGeneric>);
  add("/write-fresh/yyjson", write<YyjsonCodec>);
  add("/write-fresh/nlohmann-json", write<ReferenceWriter>);
  add("/read-fresh/simdjson-copy", read<Simdjson>);
}

}  // namespace hosq_bench::json_cases::long_unicode

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv, {hosq_bench::json_cases::long_unicode::register_case});
}
#endif
