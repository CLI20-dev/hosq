#include <benchmark/benchmark.h>

#include <string_view>

#include "bench_hosq.hh"
#include "bench_msgpack_cxx.hh"
#include "msgpack_typed_record_array_fixture.hh"
#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif
#include "triplet.hh"

namespace {

[[maybe_unused]] const bool kRegistered = [] {
  using namespace hosq_bench::typed_record_array;
  static const auto cases = hosq_bench::make_cases<NativeHosq>(
      std::string_view{kFixture, sizeof(kFixture) - 1});
  hosq_bench::register_cases<NativeHosq>(cases, "hosq");
#ifdef HOSQ_BENCH_WITH_GLAZE
  hosq_bench::register_cases<NativeGlaze>(cases, "glaze");
#endif
  hosq_bench::register_cases<NativeReference>(cases, "msgpack-cxx");
  return true;
}();

}  // namespace

BENCHMARK_MAIN();
