#pragma once

#include <benchmark/benchmark.h>

#include <cstdint>
#include <memory>
#include <string>

#include "suite.hh"
#include "verify/value.hh"

namespace hosq_bench {

template <class Reference>
struct Case {
  std::string name;
  std::shared_ptr<const Input> input;

  template <class Codec>
  void read(const char* label) const {
    const auto id = name + "/read-fresh/" + label;
    benchmark::RegisterBenchmark(id.c_str(), [input = input](benchmark::State& state) {
      if (!verify_read<Codec>(*input)) {
        state.SkipWithError("decoded value differs from expected input");
        return;
      }
      Codec::read_target(state, input->wire);
      state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(input->wire.size()));
    })->Unit(benchmark::kMicrosecond);
  }

  template <class Codec, auto ReadModel = Codec::read_model>
  void write(const char* label) const {
    const auto id = name + "/write-fresh/" + label;
    benchmark::RegisterBenchmark(id.c_str(), [input = input](benchmark::State& state) {
      const auto model = ReadModel(input->wire);
      const auto size = verify_write<Codec, Reference>(model, *input);
      if (!size) {
        state.SkipWithError("serialized value differs from expected input");
        return;
      }
      Codec::write_target(state, model);
      state.SetBytesProcessed(state.iterations() * *size);
    })->Unit(benchmark::kMicrosecond);
  }
};

}  // namespace hosq_bench
