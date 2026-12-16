#pragma once

#include <benchmark/benchmark.h>

#include <array>
#include <string_view>

namespace hosq_bench {

inline void consume(benchmark::State&, auto& result) { benchmark::DoNotOptimize(result); }

inline void consume(benchmark::State&, std::string_view output) {
  benchmark::DoNotOptimize(output.data());
  benchmark::ClobberMemory();
}

// A single callback gives the target exactly one iteration outside timing.
template <class Check>
void consume(std::array<Check, 1>& state, const auto& result) {
  state.front()(result);
}

}  // namespace hosq_bench
