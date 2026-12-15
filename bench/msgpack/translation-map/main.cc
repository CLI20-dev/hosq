#include <benchmark/benchmark.h>

#include "../adapters.hh"
#include "workloads/translation-map.hh"

namespace hosq_bench::msgpack_cases::translation_map {

using R = hosq::msgpack::Reader<>;
using W = hosq::msgpack::Writer<>;
using Fields = TranslationMapFields;
using Plain = TranslationMap;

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
    if (NativeMsgpack::semantic(NativeMsgpack::read(bytes)) != input.expected) {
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

void register_case(Seed seed) {
  const std::string name = "translation-map";
  const auto input = load<W, NativeMsgpack>(name, "msgpack", seed);
  const auto add = [&](const char* label, auto operation) {
    benchmark::RegisterBenchmark((name + label).c_str(),
                                 [input, operation](benchmark::State& state) {
                                   operation(state, *input);
                                 })
        ->Unit(benchmark::kMicrosecond);
  };
  add("/read-fresh/hosq-trusted", read<HosqModel<TrustedReader, W, Fields>>);
  add("/read-fresh/hosq", read<HosqModel<R, W, Fields>>);
  add("/write-fresh/hosq", write<HosqModel<R, W, Fields>>);
  add("/write-fresh/hosq-write-trusted",
      write<HosqModel<R, TrustedWriter, Fields>>);
  add("/read-fresh/hosq-dom-trusted",
      read<HosqModel<TrustedReader, W, hosq::Dom>>);
  add("/read-fresh/hosq-dom", read<HosqModel<R, W, hosq::Dom>>);
  add("/write-fresh/hosq-dom", write<HosqModel<R, W, hosq::Dom>>);
  add("/write-fresh/hosq-dom-write-trusted",
      write<HosqModel<R, TrustedWriter, hosq::Dom>>);
  add("/read-fresh/glaze", read<GlazeModel<glz::MSGPACK, Plain>>);
  add("/write-fresh/glaze", write<GlazeModel<glz::MSGPACK, Plain>>);
  add("/read-fresh/glaze-generic",
      read<GlazeModel<glz::MSGPACK, glz::generic_u64>>);
  add("/write-fresh/glaze-generic",
      write<GlazeModel<glz::MSGPACK, glz::generic_u64>>);
  add("/read-fresh/msgpack-cxx", read<NativeMsgpack>);
  add("/write-fresh/msgpack-cxx", write<NativeMsgpack>);
}

}  // namespace hosq_bench::msgpack_cases::translation_map

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv, {hosq_bench::msgpack_cases::translation_map::register_case});
}
#endif
