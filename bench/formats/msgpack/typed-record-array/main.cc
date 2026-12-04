#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "bench_hosq.hh"
#include "bench_msgpack_cxx.hh"
#include "msgpack_typed_record_array_fixture.hh"
#ifdef HOSQ_BENCH_WITH_GLAZE
#include "bench_glaze.hh"
#endif

namespace {

using namespace hosq_bench;
using namespace hosq_bench::typed_record_array;

const PlainDoc kPlain = make_plain_doc();
const HosqDoc kHosq = make_hosq_doc(kPlain);
const std::uint64_t kExpected = checksum(kPlain);
constexpr std::string_view kMsgPackInput{kFixture, sizeof(kFixture) - 1};

void BM_Hosq_MsgPack_Decode(benchmark::State& state) {
  {
    require_checksum("hosq msgpack decode", checksum(decode_hosq(kMsgPackInput)),
                     kExpected);
  }
  for (auto _ : state) {
    auto doc = decode_hosq(kMsgPackInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kMsgPackInput.size()));
}

void BM_MsgPackCxx_MsgPack_Decode(benchmark::State& state) {
  require_checksum("msgpack-cxx decode",
                   checksum(decode_msgpack_cxx(kMsgPackInput)), kExpected);
  for (auto _ : state) {
    auto doc = decode_msgpack_cxx(kMsgPackInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kMsgPackInput.size()));
}

void BM_Hosq_MsgPack_Encode(benchmark::State& state) {
  std::string out;
  out.reserve(kMsgPackInput.size());
  {
    encode_hosq(kHosq, out);
    require_checksum("hosq msgpack encode", checksum(decode_hosq(out)),
                     kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_hosq(kHosq, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_MsgPackCxx_MsgPack_Encode(benchmark::State& state) {
  msgpack::sbuffer buf(kMsgPackInput.size());
  encode_msgpack_cxx(kPlain, buf);
  {
    const std::string_view wire(buf.data(), buf.size());
    require_checksum("msgpack-cxx encode", checksum(decode_hosq(wire)),
                     kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_msgpack_cxx(kPlain, buf);
    benchmark::DoNotOptimize(buf.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

#ifdef HOSQ_BENCH_WITH_GLAZE
void BM_Glaze_MsgPack_Decode(benchmark::State& state) {
  const auto wire = kMsgPackInput;
  hosq_bench::require_checksum("msgpack/Decode/Glaze",
                               checksum(decode_glaze(wire)), kExpected);
  for (auto _ : state) {
    auto doc = decode_glaze(wire);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(wire.size()));
}

void BM_Glaze_MsgPack_Encode(benchmark::State& state) {
  const auto& doc = kPlain;
  std::string out;
  out.reserve(kMsgPackInput.size());
  encode_glaze(doc, out);
  hosq_bench::require_checksum("msgpack/Encode/Glaze",
                               checksum(decode_msgpack_cxx(out)), kExpected);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_glaze(doc, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Glaze_MsgPack_Decode);
BENCHMARK(BM_Glaze_MsgPack_Encode);
#endif

BENCHMARK(BM_Hosq_MsgPack_Decode);
BENCHMARK(BM_MsgPackCxx_MsgPack_Decode);
BENCHMARK(BM_Hosq_MsgPack_Encode);
BENCHMARK(BM_MsgPackCxx_MsgPack_Encode);

}  // namespace

BENCHMARK_MAIN();
