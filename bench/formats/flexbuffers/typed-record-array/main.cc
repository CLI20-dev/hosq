#include <benchmark/benchmark.h>

#include <string_view>

#include "bench_flatbuffers.hh"
#include "bench_hosq.hh"
#include "flexbuffers_typed_record_array_fixture.hh"
#include "triplet.hh"

int main(int argc, char** argv) {
  using namespace hosq_bench::typed_record_array;
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;

  static const auto cases = hosq_bench::make_cases<Hosq>(
      std::string_view{kFixture, sizeof(kFixture) - 1});
  hosq_bench::register_cases<Hosq>(cases, "hosq");
  // Glaze has no FlexBuffers codec.
  hosq_bench::register_cases<FlatBuffers>(cases, "flatbuffers");

  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
