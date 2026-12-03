#include <benchmark/benchmark.h>
#include <flatbuffers/flexbuffers.h>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/flexbuffers/reader.hh"
#include "hosq/flexbuffers/writer.hh"
#include "workload.hh"

namespace {

using hosq_bench::checksum;
using hosq_bench::HosqDoc;
using hosq_bench::PlainDoc;
using hosq_bench::PlainRecord;

struct Fixture {
  PlainDoc plain = hosq_bench::make_plain_doc();
  HosqDoc hosq_doc = hosq_bench::make_hosq_doc(plain);
  std::string wire =
      hosq_bench::encode_fixture<hosq::flexbuffers::Writer<>>(hosq_doc);
  std::uint64_t expected_checksum = checksum(plain);
};

auto fixture() -> const Fixture& {
  static const Fixture f;
  return f;
}

auto decode_hosq(std::string_view wire) -> HosqDoc {
  HosqDoc out;
  if (auto err = hosq::decode_into<hosq::flexbuffers::Reader<>>(out, wire)) {
    std::cerr << "HOSQ FlexBuffers decode failed: " << err.detail << "\n";
    std::abort();
  }
  return out;
}

auto encode_hosq(const HosqDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  hosq::flexbuffers::Writer<> writer(out);
  if (!hosq::encode_into(doc, writer)) {
    std::cerr << "HOSQ FlexBuffers encode failed: " << writer.error().detail
              << "\n";
    std::abort();
  }
  return out.size();
}

auto decode_flatbuffers(std::string_view wire) -> PlainDoc {
  auto root =
      flexbuffers::GetRoot(reinterpret_cast<const std::uint8_t*>(wire.data()),
                           wire.size())
          .AsMap();
  auto recs = root["records"].AsVector();
  PlainDoc out;
  const std::size_t n = recs.size();
  out.records.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    auto m = recs[i].AsMap();
    PlainRecord r;
    r.id = m["id"].AsUInt64();
    auto sv = m["name"].AsString();
    r.name.assign(sv.c_str(), sv.length());
    r.count = m["count"].AsInt64();
    r.ratio = m["ratio"].AsDouble();
    r.active = m["active"].AsBool();
    auto scores = m["scores"].AsVector();
    const std::size_t sn = scores.size();
    r.scores.reserve(sn);
    for (std::size_t j = 0; j < sn; ++j) {
      r.scores.push_back(scores[j].AsInt64());
    }
    out.records.push_back(std::move(r));
  }
  return out;
}

auto encode_flatbuffers(const PlainDoc& doc, flexbuffers::Builder& fbb)
    -> std::size_t {
  fbb.Clear();
  fbb.Map([&]() {
    fbb.Vector("records", [&]() {
      for (const auto& r : doc.records) {
        fbb.Map([&]() {
          fbb.UInt("id", r.id);
          fbb.String("name", r.name);
          fbb.Int("count", r.count);
          fbb.Double("ratio", r.ratio);
          fbb.Bool("active", r.active);
          fbb.Vector("scores", [&]() {
            for (auto s : r.scores) fbb.Int(s);
          });
        });
      }
    });
  });
  fbb.Finish();
  return fbb.GetSize();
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
