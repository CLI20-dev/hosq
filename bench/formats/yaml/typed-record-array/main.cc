#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <string_view>

#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif
#include "bench_hosq.hh"
#include "bench_rapidyaml.hh"
#include "bench_yaml_cpp.hh"
#include "workload.hh"
#include "yaml_typed_record_array_fixture.hh"

namespace {
using namespace hosq_bench;
using namespace hosq_bench::yaml_typed_record_array;

const PlainDoc kPlain = make_plain_doc();
const HosqDoc kHosq = make_hosq_doc(kPlain);
const std::uint64_t kExpected = checksum(kPlain);
const std::string kYamlInput{kFixture, sizeof(kFixture) - 1};

void BM_Hosq_Yaml_Decode(benchmark::State& state) {
  {
    auto check = decode_hosq(kYamlInput);
    require_checksum("hosq yaml decode", checksum(check), kExpected);
  }
  for (auto _ : state) {
    auto doc = decode_hosq(kYamlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_RapidYaml_Yaml_Decode(benchmark::State& state) {
  require_checksum("ryml decode", checksum(decode_ryml(kYamlInput)), kExpected);
  for (auto _ : state) {
    auto doc = decode_ryml(kYamlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_YamlCpp_Yaml_Decode(benchmark::State& state) {
  require_checksum("yaml-cpp decode", checksum(decode_yaml_cpp(kYamlInput)),
                   kExpected);
  for (auto _ : state) {
    auto doc = decode_yaml_cpp(kYamlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_Hosq_Yaml_Encode(benchmark::State& state) {
  std::string out;
  out.reserve(kYamlInput.size());
  {
    encode_hosq(kHosq, out);
    auto check = decode_hosq(out);
    require_checksum("hosq yaml encode", checksum(check), kExpected);
  }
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

void BM_RapidYaml_Yaml_Encode(benchmark::State& state) {
  ryml::Tree tree;
  std::string out;
  out.reserve(kYamlInput.size());
  encode_ryml(kPlain, tree, out);
  require_checksum("ryml encode", checksum(decode_ryml(out)), kExpected);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_ryml(kPlain, tree, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_YamlCpp_Yaml_Encode(benchmark::State& state) {
  {
    auto check_wire = encode_yaml_cpp(kPlain);
    require_checksum("yaml-cpp encode", checksum(decode_ryml(check_wire)),
                     kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    auto out = encode_yaml_cpp(kPlain);
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

#ifdef HOSQ_BENCH_WITH_GLAZE
void BM_Glaze_Yaml_Decode(benchmark::State& state) {
  require_checksum("glaze yaml decode", checksum(decode_glaze(kYamlInput)),
                   kExpected);
  for (auto _ : state) {
    auto doc = decode_glaze(kYamlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_Glaze_Yaml_Encode(benchmark::State& state) {
  std::string out;
  out.reserve(kYamlInput.size());
  encode_glaze(kPlain, out);
  // Glaze emits its own key order; the ordered HOSQ fixture schema is not an
  // appropriate cross-check. Decode with the independent format library.
  require_checksum("glaze yaml encode", checksum(decode_ryml(out)), kExpected);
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

BENCHMARK(BM_Glaze_Yaml_Decode);
BENCHMARK(BM_Glaze_Yaml_Encode);
#endif

BENCHMARK(BM_Hosq_Yaml_Decode);
BENCHMARK(BM_RapidYaml_Yaml_Decode);
BENCHMARK(BM_YamlCpp_Yaml_Decode);
BENCHMARK(BM_Hosq_Yaml_Encode);
BENCHMARK(BM_RapidYaml_Yaml_Encode);
BENCHMARK(BM_YamlCpp_Yaml_Encode);

}  // namespace

BENCHMARK_MAIN();
