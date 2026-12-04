#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <string_view>

#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif
#include "bench_hosq.hh"
#include "bench_tomlplusplus.hh"
#include "toml_typed_record_array_fixture.hh"
#include "workload.hh"

namespace {
using namespace hosq_bench;
using namespace hosq_bench::toml_typed_record_array;

const PlainDoc kPlain = make_plain_doc();
const HosqDoc kHosq = make_hosq_doc(kPlain);
const std::uint64_t kExpected = checksum(kPlain);
const std::string_view kTomlInput{kFixture, sizeof(kFixture) - 1};

void BM_Hosq_Toml_Decode(benchmark::State& state) {
  {
    auto check = decode_hosq(kTomlInput);
    require_checksum("hosq toml decode", checksum(check), kExpected);
  }
  for (auto _ : state) {
    auto doc = decode_hosq(kTomlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kTomlInput.size()));
}

void BM_Tomlpp_Toml_Decode(benchmark::State& state) {
  require_checksum("toml++ decode", checksum(decode_tomlpp(kTomlInput)),
                   kExpected);
  for (auto _ : state) {
    auto doc = decode_tomlpp(kTomlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kTomlInput.size()));
}

void BM_Hosq_Toml_Encode(benchmark::State& state) {
  {
    std::string check_wire;
    encode_hosq(kHosq, check_wire);
    auto check = decode_hosq(check_wire);
    require_checksum("hosq toml encode", checksum(check), kExpected);
  }
  std::string out;
  out.reserve(kTomlInput.size());
  std::size_t bytes = 0;
  for (auto _ : state) {
    out.clear();
    encode_hosq(kHosq, out);
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_Tomlpp_Toml_Encode(benchmark::State& state) {
  {
    auto check_wire = encode_tomlpp(kPlain);
    require_checksum("toml++ encode", checksum(decode_tomlpp(check_wire)),
                     kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    auto out = encode_tomlpp(kPlain);
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

#ifdef HOSQ_BENCH_WITH_GLAZE
void BM_Glaze_Toml_Decode(benchmark::State& state) {
  require_checksum("glaze toml decode", checksum(decode_glaze(kTomlInput)),
                   kExpected);
  for (auto _ : state) {
    auto doc = decode_glaze(kTomlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kTomlInput.size()));
}

void BM_Glaze_Toml_Encode(benchmark::State& state) {
  std::string out;
  out.reserve(kTomlInput.size());
  encode_glaze(kPlain, out);
  // Glaze emits its own key order; the ordered HOSQ fixture schema is not an
  // appropriate cross-check. Decode with the independent format library.
  require_checksum("glaze toml encode", checksum(decode_tomlpp(out)), kExpected);
  std::size_t bytes = 0;
  for (auto _ : state) {
    out.clear();
    encode_glaze(kPlain, out);
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Glaze_Toml_Decode);
BENCHMARK(BM_Glaze_Toml_Encode);
#endif

BENCHMARK(BM_Hosq_Toml_Decode);
BENCHMARK(BM_Tomlpp_Toml_Decode);
BENCHMARK(BM_Hosq_Toml_Encode);
BENCHMARK(BM_Tomlpp_Toml_Encode);

}  // namespace

BENCHMARK_MAIN();
