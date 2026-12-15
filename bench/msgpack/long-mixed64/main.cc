#include <benchmark/benchmark.h>

#include "../adapters.hh"
#include "profile.hh"

namespace hosq_bench::msgpack_cases::long_mixed64 {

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

void register_case(Seed seed) {
  const std::string name = "long-mixed64";
  const auto input =
      load_profile<Typed::Writer, Reference>(name, "msgpack", seed);
  const auto add = [&](const char* label, auto operation) {
    benchmark::RegisterBenchmark((name + label).c_str(),
                                 [input, operation](benchmark::State& state) {
                                   operation(state, *input);
                                 })
        ->Unit(benchmark::kMicrosecond);
  };
  add("/read-fresh/hosq", read<Typed>);
  add("/read-fresh/hosq-dom", read<Dom>);
  add("/read-fresh/glaze", read<GlazeTyped>);
  add("/read-fresh/glaze-generic", read<Generic>);
  add("/read-fresh/msgpack-cxx", read<Reference>);
  add("/read-fresh/hosq-trusted",
      read<HosqCodec<TrustedReader, Typed::Writer, HosqDoc>>);
  add("/read-fresh/hosq-dom-trusted",
      read<HosqCodec<TrustedReader, Typed::Writer, hosq::Dom>>);
  add("/write-fresh/hosq-write-trusted",
      write<HosqCodec<hosq::msgpack::Reader<>, TrustedWriter, HosqDoc>>);
  add("/write-fresh/hosq-dom-write-trusted",
      write<HosqCodec<hosq::msgpack::Reader<>, TrustedWriter, hosq::Dom>>);
  add("/write-fresh/hosq", write<Typed>);
  add("/write-fresh/hosq-dom", write<Dom>);
  add("/write-fresh/glaze", write<GlazeTyped>);
  add("/write-fresh/glaze-generic", write<Generic>);
  add("/write-fresh/msgpack-cxx", write<ReferenceWriter>);
}

}  // namespace hosq_bench::msgpack_cases::long_mixed64

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(
      argc, argv, {hosq_bench::msgpack_cases::long_mixed64::register_case});
}
#endif
