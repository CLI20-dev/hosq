#pragma once

#include <benchmark/benchmark.h>

#include "hosq.hh"
#include "input.hh"

namespace hosq_bench {

template <class Codec, class Reference>
void write_fresh(benchmark::State& state, const Input& input) {
  const auto model = [&] {
    if constexpr (requires { Codec::prepare(input.plain); })
      return Codec::prepare(input.plain);
    else
      return Codec::read(input.wire);
  }();
  auto sample = Codec::make_buffer();
  Codec::write(model, sample);
  const auto bytes = Codec::bytes(sample);
  if (Reference::records(Reference::read(bytes)) != input.plain) {
    state.SkipWithError("encoded document differs from expected records");
    return;
  }
  for (auto _ : state) {
    auto out = Codec::make_buffer();
    Codec::write(model, out);
    benchmark::DoNotOptimize(Codec::bytes(out).data());
    benchmark::ClobberMemory();
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(bytes.size()));
}

}  // namespace hosq_bench
