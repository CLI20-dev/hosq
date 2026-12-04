#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "bench_hosq.hh"
#include "bench_libcbor.hh"
#include "bench_nlohmann.hh"
#include "cbor_typed_record_array_fixture.hh"
#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif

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

void BM_Hosq_Cbor_Decode(benchmark::State& state) {
  const auto& f = fixture();
  hosq_bench::require_checksum("CBOR/Decode/HOSQ", checksum(decode_hosq(f.wire)),
                               f.expected_checksum);
  for (auto _ : state) {
    auto doc = decode_hosq(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Libcbor_Cbor_Decode(benchmark::State& state) {
  const auto& f = fixture();
  hosq_bench::require_checksum("CBOR/Decode/libcbor",
                               checksum(decode_libcbor(f.wire)),
                               f.expected_checksum);
  for (auto _ : state) {
    auto doc = decode_libcbor(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Nlohmann_Cbor_Decode(benchmark::State& state) {
  const auto& f = fixture();
  hosq_bench::require_checksum("CBOR/Decode/nlohmann",
                               checksum(decode_nlohmann(f.wire)),
                               f.expected_checksum);
  for (auto _ : state) {
    auto doc = decode_nlohmann(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Hosq_Cbor_Encode(benchmark::State& state) {
  const auto& f = fixture();
  std::string out;
  out.reserve(f.wire.size());
  encode_hosq(f.hosq_doc, out);
  hosq_bench::require_checksum("CBOR/Encode/HOSQ", checksum(decode_hosq(out)),
                               f.expected_checksum);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_hosq(f.hosq_doc, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_Libcbor_Cbor_Encode(benchmark::State& state) {
  const auto& f = fixture();
  std::vector<unsigned char> out(f.wire.size() * 2 + 1024);
  std::size_t len = encode_libcbor(f.plain, out);
  hosq_bench::require_checksum(
      "CBOR/Encode/libcbor",
      checksum(decode_hosq(
          std::string_view(reinterpret_cast<const char*>(out.data()), len))),
      f.expected_checksum);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_libcbor(f.plain, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_Nlohmann_Cbor_Encode(benchmark::State& state) {
  const auto& f = fixture();
  std::vector<std::uint8_t> out;
  out.reserve(f.wire.size());
  encode_nlohmann(f.plain, out);
  std::string_view check_sv(reinterpret_cast<const char*>(out.data()),
                            out.size());
  hosq_bench::require_checksum("CBOR/Encode/nlohmann",
                               checksum(decode_hosq(check_sv)),
                               f.expected_checksum);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_nlohmann(f.plain, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

#ifdef HOSQ_BENCH_WITH_GLAZE
void BM_Glaze_Cbor_Decode(benchmark::State& state) {
  const auto& f = fixture();
  hosq_bench::require_checksum(
      "CBOR/Decode/Glaze", checksum(decode_glaze(f.wire)), f.expected_checksum);
  for (auto _ : state) {
    auto doc = decode_glaze(f.wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(f.wire.size()));
}

void BM_Glaze_Cbor_Encode(benchmark::State& state) {
  const auto& f = fixture();
  const auto doc = to_ordinary_cbor_doc(f.plain);
  std::string out;
  out.reserve(f.wire.size());
  encode_glaze(doc, out);
  hosq_bench::require_checksum("CBOR/Encode/Glaze", checksum(decode_hosq(out)),
                               f.expected_checksum);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_glaze(doc, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Glaze_Cbor_Decode);
BENCHMARK(BM_Glaze_Cbor_Encode);
#endif

BENCHMARK(BM_Hosq_Cbor_Decode);
BENCHMARK(BM_Libcbor_Cbor_Decode);
BENCHMARK(BM_Nlohmann_Cbor_Decode);
BENCHMARK(BM_Hosq_Cbor_Encode);
BENCHMARK(BM_Libcbor_Cbor_Encode);
BENCHMARK(BM_Nlohmann_Cbor_Encode);

}  // namespace

BENCHMARK_MAIN();
