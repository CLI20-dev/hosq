#include <benchmark/benchmark.h>

#include <string_view>

#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif
#include "bench_hosq.hh"
#include "bench_tomlplusplus.hh"
#include "toml_typed_record_array_fixture.hh"
#include "triplet.hh"

namespace {
using hosq_bench::make_cases;
using hosq_bench::register_cases;
using namespace hosq_bench::toml_typed_record_array;

const auto kCases = make_cases<NativeHosq>(
    std::string_view{kFixture, sizeof(kFixture) - 1});

}  // namespace

int main(int argc, char** argv) {
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  register_cases<NativeHosq>(kCases, "hosq");
#ifdef HOSQ_BENCH_WITH_GLAZE
  register_cases<Glaze>(kCases, "glaze");
#endif
  register_cases<TomlPlusPlus>(kCases, "toml++");
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
