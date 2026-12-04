#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "bench_hosq.hh"
#include "bench_flatbuffers.hh"
#include "flexbuffers_typed_record_array_fixture.hh"

namespace {

using hosq_bench::checksum;
using hosq_bench::HosqDoc;
using hosq_bench::PlainDoc;
using namespace hosq_bench::typed_record_array;

struct Fixture {
  PlainDoc plain = hosq_bench::make_plain_doc();
  HosqDoc hosq_doc = hosq_bench::make_hosq_doc(plain);
  std::string_view wire{kFixture, sizeof(kFixture) - 1};
  std::uint64_t expected_checksum = checksum(plain);
};

auto fixture() -> const Fixture& {
  static const Fixture f;
  return f;
}

void BM_Hosq_FlexBuffers_Decode(benchmark::State& state) {
  const auto& f = fixture();
  hosq_bench::require_checksum("FlexBuffers/Decode/HOSQ",
                               checksum(decode_hosq(f.wire)),
                               f.expected_checksum);
  for (auto _ : state) {
    auto doc = decode_hosq(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_FlatBuffers_FlexBuffers_Decode(benchmark::State& state) {
  const auto& f = fixture();
  hosq_bench::require_checksum("FlexBuffers/Decode/flatbuffers",
                               checksum(decode_flatbuffers(f.wire)),
                               f.expected_checksum);
  for (auto _ : state) {
    auto doc = decode_flatbuffers(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Hosq_FlexBuffers_Encode(benchmark::State& state) {
  const auto& f = fixture();
  std::string out;
  out.reserve(f.wire.size());
  encode_hosq(f.hosq_doc, out);
  hosq_bench::require_checksum("FlexBuffers/Encode/HOSQ",
                               checksum(decode_hosq(out)), f.expected_checksum);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_hosq(f.hosq_doc, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_FlatBuffers_FlexBuffers_Encode(benchmark::State& state) {
  const auto& f = fixture();
  flexbuffers::Builder fbb(f.wire.size());
  encode_flatbuffers(f.plain, fbb);
  std::string_view check_sv(
      reinterpret_cast<const char*>(fbb.GetBuffer().data()), fbb.GetSize());
  hosq_bench::require_checksum("FlexBuffers/Encode/flatbuffers",
                               checksum(decode_hosq(check_sv)),
                               f.expected_checksum);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_flatbuffers(f.plain, fbb);
    benchmark::DoNotOptimize(fbb.GetBuffer().data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Hosq_FlexBuffers_Decode);
BENCHMARK(BM_FlatBuffers_FlexBuffers_Decode);
BENCHMARK(BM_Hosq_FlexBuffers_Encode);
BENCHMARK(BM_FlatBuffers_FlexBuffers_Encode);

}  // namespace

BENCHMARK_MAIN();
