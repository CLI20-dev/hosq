#include <benchmark/benchmark.h>

#include <string_view>

#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif
#include "bench_hosq.hh"
#include "bench_nlohmann.hh"
#include "json_typed_record_array_fixture.hh"
#include "triplet.hh"

int main(int argc, char** argv) {
  using namespace hosq_bench::json_case;
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;

  static const auto cases = hosq_bench::make_cases<Hosq>(
      std::string_view{kFixture, sizeof(kFixture) - 1});
  hosq_bench::register_cases<Hosq>(cases, "hosq");
#ifdef HOSQ_BENCH_WITH_GLAZE
  hosq_bench::register_cases<Glaze>(cases, "glaze");
#endif
  hosq_bench::register_cases<Nlohmann>(cases, "nlohmann-json");

  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
