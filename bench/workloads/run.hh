#pragma once

#include <benchmark/benchmark.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "hosq/format/json/writer.hh"
#include "suite.hh"
#include "workloads/wire.hh"

namespace hosq_bench::workloads {

struct DocumentInput {
  std::string wire;
  nlohmann::json expected;
};

template <class Writer>
auto load(std::string_view name, std::string_view fmt,
          std::optional<std::uint32_t> seed) {
  const std::filesystem::path root = HOSQ_BENCH_READ_DIR;
  const auto source =
      Json::parse(read_fixture(fixture_path(root, "json", name)));
  auto wire = read_fixture(fixture_path(root, fmt, name));
  if (seed) {
    std::mt19937 rng(*seed);
    auto ordered = shuffled(source, rng);
    if (fmt != "json" && name == "natural-earth")
      normalize_land_numbers(ordered);
    wire = encode_fixture<Writer>(ordered);
  }
  record_wire_context(name, wire);
  return std::make_shared<const DocumentInput>(
      DocumentInput{std::move(wire), source});
}

template <class Codec>
void measure_read(const std::shared_ptr<const DocumentInput>& input,
                  const std::string& name, std::string_view label) {
  benchmark::RegisterBenchmark(
      (name + "/read-fresh/" + std::string(label)).c_str(),
      [input](benchmark::State& state) {
        {
          const auto result = Codec::read(input->wire);
          if (Codec::semantic(result) != input->expected) {
            state.SkipWithError("read result differs from canonical JSON");
            return;
          }
        }
        for (auto _ : state) {
          auto result = Codec::read(input->wire);
          benchmark::DoNotOptimize(result);
        }
        state.SetBytesProcessed(state.iterations() *
                                static_cast<std::int64_t>(input->wire.size()));
      })
      ->Unit(benchmark::kMicrosecond);
}

template <class Codec, class Native>
void measure_write(const std::shared_ptr<const DocumentInput>& input,
                   const std::string& name, std::string_view label) {
  benchmark::RegisterBenchmark(
      (name + "/write-fresh/" + std::string(label)).c_str(),
      [input](benchmark::State& state) {
        const auto model = [&] {
          if constexpr (requires { Codec::prepare(*input); })
            return Codec::prepare(*input);
          else
            return Codec::read(input->wire);
        }();
        std::int64_t size{};
        {
          auto sample = Codec::make_buffer();
          Codec::write(model, sample);
          const auto bytes = Codec::bytes(sample);
          if (Native::semantic(Native::read(bytes)) != input->expected) {
            state.SkipWithError(
                "serialized document differs from canonical JSON");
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
      })
      ->Unit(benchmark::kMicrosecond);
}

template <class Codec, class Native>
void measure(const std::shared_ptr<const DocumentInput>& input,
             const std::string& name, std::string_view label) {
  measure_read<Codec>(input, name, label);
  measure_write<Codec, Native>(input, name, label);
}

template <class R, class W, class Doc>
struct HosqModel : HosqCodec<R, W, Doc> {
  static auto semantic(const hosq::Document<Doc>& doc) {
    std::string bytes;
    if (auto error = hosq::dump<hosq::json::Writer<>>(*doc, bytes))
      throw std::runtime_error(std::string(error.detail));
    return nlohmann::json::parse(bytes);
  }
};

struct StringBuffer {
  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

}  // namespace hosq_bench::workloads
