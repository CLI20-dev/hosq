#include <benchmark/benchmark.h>

#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_nlohmann.hh"
#include "bench_simdjson.hh"
#include "bench_yyjson.hh"
#include "profile.hh"

namespace hosq_bench::json_cases::sparse_short {

template <class Codec, class Verify = Reference>
void bench_read(benchmark::State& state, const Input& input) {
  if (!verify_read<Codec, Verify>(input)) {
    state.SkipWithError("decoded document differs from expected records");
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
void bench_write(benchmark::State& state, const Input& input) {
  const auto model = prepare_write<Codec>(input.wire, input.plain);
  const auto size = verify_write<Codec, Reference>(model, input);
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
  const std::string name = "sparse-short";
  const auto input =
      load_profile<HosqTyped::Writer, Reference>(name, "json", order);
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
  add("/read-fresh/glaze", bench_read<GlazeTyped>);
  add("/read-fresh/glaze-generic", bench_read<GlazeGeneric>);
  add("/read-fresh/yyjson", bench_read<YyjsonCodec>);
  add("/read-fresh/nlohmann-json", bench_read<Reference>);
  add("/write-fresh/hosq-write-trusted",
      bench_write<TypedWriteWithoutUtf8Check>);
  add("/write-fresh/hosq-dom-write-trusted",
      bench_write<DomWriteWithoutUtf8Check>);
  add("/write-fresh/hosq", bench_write<HosqTyped>);
  add("/write-fresh/hosq-dom", bench_write<HosqDom>);
  add("/write-fresh/glaze", bench_write<GlazeTyped>);
  add("/write-fresh/glaze-generic", bench_write<GlazeGeneric>);
  add("/write-fresh/yyjson", bench_write<YyjsonCodec>);
  add("/write-fresh/nlohmann-json", bench_write<ReferenceWriter>);
  add("/read-fresh/simdjson-copy", bench_read<Simdjson>);
}

}  // namespace hosq_bench::json_cases::sparse_short

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv, {hosq_bench::json_cases::sparse_short::register_case});
}
#endif
