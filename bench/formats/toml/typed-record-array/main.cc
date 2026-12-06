#include <benchmark/benchmark.h>

#include <concepts>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_tomlplusplus.hh"
#include "fixture.hh"
#include "input.hh"

namespace hosq_bench {

struct BenchmarkCase {
  std::string name;
  PlainDoc plain;
  std::string wire;
};

namespace benchmark_detail {

template <class Field>
auto field_value(const Field& field) -> decltype(auto) {
  const auto& value = *field;
  if constexpr (requires { value.has_value(); }) {
    if (!value.has_value()) std::abort();
    return value.value();
  } else {
    return (value);
  }
}

inline auto matches_row(const PlainRecord& a, const PlainRecord& b) -> bool {
  return a.id == b.id && a.name == b.name && a.count == b.count &&
         a.ratio == b.ratio && a.active == b.active && a.scores == b.scores &&
         a.samples == b.samples;
}

template <class Doc>
auto matches(const Doc& actual, const PlainDoc& expected) -> bool {
  const auto& values = [&]() -> decltype(auto) {
    if constexpr (std::same_as<Doc, PlainDoc>)
      return (actual.records);
    else
      return field_value(actual.records);
  }();
  if (values.size() != expected.records.size()) return false;
  for (std::size_t i = 0; i < values.size(); ++i) {
    const auto& a = values[i];
    const auto& b = expected.records[i];
    if constexpr (std::same_as<Doc, PlainDoc>) {
      if (!matches_row(a, b)) return false;
    } else {
      if (field_value(a.id) != b.id || field_value(a.name) != b.name ||
          field_value(a.count) != b.count || field_value(a.ratio) != b.ratio ||
          field_value(a.active) != b.active ||
          field_value(a.scores) != b.scores ||
          field_value(a.samples) != b.samples)
        return false;
    }
  }
  return true;
}

inline void check(bool good, std::string_view lib, std::string_view label,
                  std::string_view mode) {
  if (good) return;
  std::cerr << label << '/' << mode << '/' << lib << ": value mismatch\n";
  std::abort();
}

template <class Codec>
void read_fresh(benchmark::State& state, const BenchmarkCase& input,
                std::string_view lib) {
  check(matches(Codec::read(input.wire), input.plain), lib, input.name,
        "read-fresh");
  for (auto _ : state) {
    auto value = Codec::read(input.wire);
    benchmark::DoNotOptimize(value);
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(input.wire.size()));
}

template <class Codec>
void write_fresh(benchmark::State& state, const BenchmarkCase& input,
                 std::string_view lib) {
  const auto model = Codec::prepare(input.plain);
  auto check_output = Codec::make_buffer();
  Codec::write(model, check_output);
  const auto wire = Codec::bytes(check_output);
  check(matches(Codec::read(wire), input.plain), lib, input.name, "write-fresh");

  for (auto _ : state) {
    auto output = Codec::make_buffer();
    Codec::write(model, output);
    benchmark::DoNotOptimize(Codec::bytes(output).data());
    benchmark::ClobberMemory();
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(wire.size()));
}

}  // namespace benchmark_detail

template <class Source>
auto make_cases(std::string_view fixed_wire) -> std::vector<BenchmarkCase> {
  std::vector<BenchmarkCase> out;
  out.push_back({"mixed-types", make_plain_doc(), std::string(fixed_wire)});
  for (const std::string_view name :
       {"sparse-short", "long-mixed64", "escaped-text", "long-ascii",
        "long-escaped", "long-unicode"}) {
    auto plain = make_values(name);
    const auto model = Source::prepare(plain);
    auto buffer = Source::make_buffer();
    Source::write(model, buffer);
    const auto wire = Source::bytes(buffer);
    out.push_back({std::string(name), std::move(plain), std::string(wire)});
  }
  return out;
}

template <class Codec>
void register_cases(const std::vector<BenchmarkCase>& cases,
                    std::string_view name) {
  for (const auto& input : cases) {
    const auto register_mode = [&](std::string_view mode, auto run) {
      auto label =
          input.name + "/" + std::string(mode) + "/" + std::string(name);
      benchmark::RegisterBenchmark(label.c_str(), run, &input, name)
          ->Unit(benchmark::kMicrosecond);
    };
    register_mode("read-fresh",
                  [](benchmark::State& state, const BenchmarkCase* input,
                     std::string_view lib) {
                    benchmark_detail::read_fresh<Codec>(state, *input, lib);
                  });
    register_mode("write-fresh",
                  [](benchmark::State& state, const BenchmarkCase* input,
                     std::string_view lib) {
                    benchmark_detail::write_fresh<Codec>(state, *input, lib);
                  });
  }
}

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench::toml_typed_record_array;
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;

  const auto cases = hosq_bench::make_cases<Hosq>(
      std::string_view{kFixture, sizeof(kFixture) - 1});
  hosq_bench::register_cases<Hosq>(cases, "hosq");
  hosq_bench::register_cases<Glaze>(cases, "glaze");
  hosq_bench::register_cases<TomlPlusPlus>(cases, "toml++");

  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
