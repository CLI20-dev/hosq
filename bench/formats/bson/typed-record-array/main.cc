#include <benchmark/benchmark.h>

#include "bench_hosq.hh"
#include "bench_libbson.hh"
#include "bson_typed_record_array_fixture.hh"
#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif

namespace {
using namespace hosq_bench::bson_typed_record_array;
using hosq_bench::HosqDoc;
using hosq_bench::PlainDoc;
using hosq_bench::PlainRecord;

void verify(const PlainDoc& actual, const PlainDoc& expected) {
  if (actual.records.size() != expected.records.size()) std::abort();
  for (std::size_t i = 0; i < actual.records.size(); ++i) {
    const auto& a = actual.records[i];
    const auto& b = expected.records[i];
    if (a.id != b.id || a.name != b.name || a.count != b.count ||
        a.ratio != b.ratio || a.active != b.active || a.scores != b.scores) {
      std::cerr << "BSON benchmark mismatch at record " << i << '\n';
      std::abort();
    }
  }
}

void verify(const HosqDoc& actual, const PlainDoc& expected) {
  PlainDoc plain;
  plain.records.reserve((*actual.records).value().size());
  for (const auto& r : (*actual.records).value()) {
    plain.records.push_back(PlainRecord{
        (*r.id).value(), (*r.name).value(), (*r.count).value(), (*r.ratio).value(),
        (*r.active).value(), (*r.scores).value()});
  }
  verify(plain, expected);
}

struct Fixture {
  PlainDoc plain = hosq_bench::make_plain_doc();
  HosqDoc hosq_doc = hosq_bench::make_hosq_doc(plain);
  std::string_view wire{kFixture, sizeof(kFixture) - 1};
};

auto fixture() -> const Fixture& {
  static const Fixture test_case;
  return test_case;
}

void BM_Hosq_Bson_Decode(benchmark::State& state) {
  const auto& f = fixture();
  verify(decode_hosq(f.wire), f.plain);
  for (auto _ : state) {
    auto doc = decode_hosq(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Libbson_Bson_Decode(benchmark::State& state) {
  const auto& f = fixture();
  verify(decode_libbson(f.wire), f.plain);
  for (auto _ : state) {
    auto doc = decode_libbson(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Hosq_Bson_Encode(benchmark::State& state) {
  const auto& f = fixture();
  std::string out;
  out.reserve(f.wire.size());
  encode_hosq(f.hosq_doc, out);
  verify(decode_libbson(out), f.plain);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_hosq(f.hosq_doc, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_Libbson_Bson_Encode(benchmark::State& state) {
  const auto& f = fixture();
  bson_t root;
  bson_init(&root);
  std::size_t len = encode_libbson(f.plain, root);
  verify(decode_hosq(std::string_view(
             reinterpret_cast<const char*>(bson_get_data(&root)), len)), f.plain);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_libbson(f.plain, root);
    benchmark::DoNotOptimize(bson_get_data(&root));
  }
  bson_destroy(&root);
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

#ifdef HOSQ_BENCH_WITH_GLAZE
void BM_Glaze_Bson_Decode(benchmark::State& state) {
  const auto& f = fixture();
  verify(decode_glaze(f.wire), f.plain);
  for (auto _ : state) {
    auto doc = decode_glaze(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Glaze_Bson_Encode(benchmark::State& state) {
  const auto& f = fixture();
  std::string out;
  out.reserve(f.wire.size());
  encode_glaze(f.plain, out);
  verify(decode_libbson(out), f.plain);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_glaze(f.plain, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Glaze_Bson_Decode);
BENCHMARK(BM_Glaze_Bson_Encode);
#endif

BENCHMARK(BM_Hosq_Bson_Decode);
BENCHMARK(BM_Libbson_Bson_Decode);
BENCHMARK(BM_Hosq_Bson_Encode);
BENCHMARK(BM_Libbson_Bson_Encode);
}  // namespace

BENCHMARK_MAIN();
