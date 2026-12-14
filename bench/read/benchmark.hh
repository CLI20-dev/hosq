#pragma once

#include <benchmark/benchmark.h>

#include <algorithm>
#include <concepts>
#include <tuple>

#include "hosq.hh"
#include "input.hh"

namespace hosq_bench {

template <class Codec, class Reference>
void read_fresh(benchmark::State& state, const Input& input) {
  const auto verified = [&] {
    const auto sample = Codec::read(input.wire);
    if constexpr (std::same_as<Codec, Reference>) {
      return Reference::records(sample) == input.plain;
    } else if constexpr (requires { sample.records.size(); }) {
      const auto fields = [](const auto& row) {
        return std::tie(row.id, row.name, row.count, row.ratio, row.active,
                        row.scores, row.samples);
      };
      return std::ranges::equal(sample.records, input.plain.records, {}, fields,
                                fields);
    } else if constexpr (requires { *sample->records; }) {
      return matches(*sample, input.plain);
    } else if constexpr (requires { *sample.records; }) {
      return matches(sample, input.plain);
    } else {
      auto output = Codec::make_buffer();
      Codec::write(sample, output);
      return Reference::records(Reference::read(Codec::bytes(output))) ==
             input.plain;
    }
  }();
  if (!verified) {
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

}  // namespace hosq_bench
