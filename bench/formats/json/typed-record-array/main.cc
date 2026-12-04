#include <benchmark/benchmark.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "bench_hosq.hh"
#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif
#include "json_typed_record_array_fixture.hh"
#include "workload.hh"

namespace {

using namespace hosq_bench;
using hosq_bench::json_case::Hosq;
#ifdef HOSQ_BENCH_WITH_GLAZE
using hosq_bench::json_case::Glaze;
#endif

constexpr std::string_view kWire{kFixture, sizeof(kFixture) - 1};

auto matches(const Hosq::Doc& actual, const PlainDoc& expected) -> bool {
  const auto& records = *actual.records;
  if (!records || records->size() != expected.records.size()) return false;
  for (std::size_t i = 0; i < records->size(); ++i) {
    const auto& a = (*records)[i];
    const auto& b = expected.records[i];
    if (*a.id != b.id || *a.name != b.name || *a.count != b.count ||
        *a.ratio != b.ratio || *a.active != b.active || *a.scores != b.scores)
      return false;
  }
  return true;
}

#ifdef HOSQ_BENCH_WITH_GLAZE
auto matches(const PlainDoc& actual, const PlainDoc& expected) -> bool {
  if (actual.records.size() != expected.records.size()) return false;
  for (std::size_t i = 0; i < actual.records.size(); ++i) {
    const auto& a = actual.records[i];
    const auto& b = expected.records[i];
    if (a.id != b.id || a.name != b.name || a.count != b.count ||
        a.ratio != b.ratio || a.active != b.active || a.scores != b.scores)
      return false;
  }
  return true;
}
#endif

void check_wire(std::string_view label, std::string_view wire,
                const PlainDoc& expected) {
  if (!matches(Hosq::read(wire), expected)
#ifdef HOSQ_BENCH_WITH_GLAZE
      || !matches(Glaze::read(wire), expected)
#endif
  ) {
    std::cerr << label << ": JSON differs from the typed fixture\n";
    std::abort();
  }
}

struct Fixture {
  PlainDoc plain = make_plain_doc();
  Hosq::Doc hosq_doc = Hosq::from_plain(plain);

  Fixture() {
    check_wire("fixture", kWire, plain);
    std::string output;
    Hosq::write(hosq_doc, output);
    check_wire("HOSQ writer", output, plain);
#ifdef HOSQ_BENCH_WITH_GLAZE
    output.clear();
    Glaze::write(plain, output);
    check_wire("Glaze writer", output, plain);
#endif
  }

  template <class T>
  auto doc() const -> const T& {
    if constexpr (std::same_as<T, Hosq::Doc>)
      return hosq_doc;
    else
      return plain;
  }
};

auto fixture() -> const Fixture& {
  static const Fixture value;
  return value;
}

void set_bytes(benchmark::State& state, std::size_t size) {
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(size));
}

template <class Codec>
void read_fresh(benchmark::State& state) {
  (void)fixture();
  for (auto _ : state) {
    auto doc = Codec::read(kWire);
    benchmark::DoNotOptimize(doc);
  }
  set_bytes(state, kWire.size());
}

template <class Codec, bool Reserved>
void write_records(benchmark::State& state) {
  const auto& input = fixture().doc<typename Codec::Doc>();
  std::string reserved;
  if constexpr (Reserved) reserved.reserve(kWire.size());
  std::size_t bytes = 0;
  for (auto _ : state) {
    std::string fresh;
    auto& output = Reserved ? reserved : fresh;
    output.clear();
    Codec::write(input, output);
    bytes = output.size();
    benchmark::DoNotOptimize(output.data());
    benchmark::ClobberMemory();
  }
  set_bytes(state, bytes);
}

BENCHMARK_TEMPLATE(read_fresh, Hosq)->Name("HOSQ/read-fresh");
BENCHMARK_TEMPLATE(write_records, Hosq, false)->Name("HOSQ/write-fresh");
BENCHMARK_TEMPLATE(write_records, Hosq, true)->Name("HOSQ/write-reserved");
#ifdef HOSQ_BENCH_WITH_GLAZE
BENCHMARK_TEMPLATE(read_fresh, Glaze)->Name("Glaze/read-fresh");
BENCHMARK_TEMPLATE(write_records, Glaze, false)->Name("Glaze/write-fresh");
BENCHMARK_TEMPLATE(write_records, Glaze, true)->Name("Glaze/write-reserved");
#endif

}  // namespace

BENCHMARK_MAIN();
