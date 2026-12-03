#include <benchmark/benchmark.h>

#include <msgpack.hpp>
#include <string>

#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"
#include "workload.hh"

namespace {
using namespace hosq_bench;

const PlainDoc kPlain = make_plain_doc();
const HosqDoc kHosq = make_hosq_doc(kPlain);
const std::uint64_t kExpected = checksum(kPlain);
const std::string kMsgPackInput = encode_fixture<hosq::msgpack::Writer<>>(kHosq);

auto decode_msgpack_cxx(std::string_view input) -> PlainDoc {
  const auto oh = msgpack::unpack(input.data(), input.size());
  const auto& root = oh.get();
  PlainDoc doc;
  const auto& map = root.via.map;
  for (std::uint32_t m = 0; m < map.size; ++m) {
    const auto key = map.ptr[m].key.as<std::string_view>();
    if (key != "records") continue;
    const auto& arr = map.ptr[m].val.via.array;
    doc.records.reserve(arr.size);
    for (std::uint32_t i = 0; i < arr.size; ++i) {
      const auto& obj = arr.ptr[i].via.map;
      PlainRecord r;
      for (std::uint32_t j = 0; j < obj.size; ++j) {
        const auto k = obj.ptr[j].key.as<std::string_view>();
        const auto& v = obj.ptr[j].val;
        if (k == "id")
          r.id = v.as<std::uint64_t>();
        else if (k == "name")
          r.name = v.as<std::string>();
        else if (k == "count")
          r.count = v.as<std::int64_t>();
        else if (k == "ratio")
          r.ratio = v.as<double>();
        else if (k == "active")
          r.active = v.as<bool>();
        else if (k == "scores") {
          const auto& sa = v.via.array;
          r.scores.reserve(sa.size);
          for (std::uint32_t s = 0; s < sa.size; ++s)
            r.scores.push_back(sa.ptr[s].as<std::int64_t>());
        }
      }
      doc.records.push_back(std::move(r));
    }
  }
  return doc;
}

auto encode_msgpack_cxx(const PlainDoc& doc, msgpack::sbuffer& buf)
    -> std::size_t {
  buf.clear();
  msgpack::packer<msgpack::sbuffer> pk(&buf);
  pk.pack_map(1);
  pk.pack(std::string_view("records"));
  pk.pack_array(static_cast<std::uint32_t>(doc.records.size()));
  for (const auto& r : doc.records) {
    pk.pack_map(6);
    pk.pack(std::string_view("active"));
    pk.pack(r.active);
    pk.pack(std::string_view("count"));
    pk.pack(r.count);
    pk.pack(std::string_view("id"));
    pk.pack(r.id);
    pk.pack(std::string_view("name"));
    pk.pack(r.name);
    pk.pack(std::string_view("ratio"));
    pk.pack(r.ratio);
    pk.pack(std::string_view("scores"));
    pk.pack_array(static_cast<std::uint32_t>(r.scores.size()));
    for (auto s : r.scores) pk.pack(s);
  }
  return buf.size();
}

void BM_Hosq_MsgPack_Decode(benchmark::State& state) {
  {
    HosqDoc check;
    if (hosq::parse<hosq::msgpack::Reader<>>(check, kMsgPackInput)) std::abort();
    require_checksum("hosq msgpack decode", checksum(check), kExpected);
  }
  for (auto _ : state) {
    HosqDoc doc;
    const auto err = hosq::parse<hosq::msgpack::Reader<>>(doc, kMsgPackInput);
    if (err) std::abort();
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
    hosq::msgpack::Writer<> w(out);
    if (!hosq::encode_into(kHosq, w)) std::abort();
    HosqDoc check;
    if (hosq::parse<hosq::msgpack::Reader<>>(check, out)) std::abort();
    require_checksum("hosq msgpack encode", checksum(check), kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    out.clear();
    hosq::msgpack::Writer<> writer(out);
    if (!hosq::encode_into(kHosq, writer)) std::abort();
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_MsgPackCxx_MsgPack_Encode(benchmark::State& state) {
  msgpack::sbuffer buf(kMsgPackInput.size());
  encode_msgpack_cxx(kPlain, buf);
  {
    HosqDoc check;
    if (hosq::parse<hosq::msgpack::Reader<>>(
            check, std::string_view(buf.data(), buf.size())))
      std::abort();
    require_checksum("msgpack-cxx encode", checksum(check), kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_msgpack_cxx(kPlain, buf);
    benchmark::DoNotOptimize(buf.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Hosq_MsgPack_Decode);
BENCHMARK(BM_MsgPackCxx_MsgPack_Decode);
BENCHMARK(BM_Hosq_MsgPack_Encode);
BENCHMARK(BM_MsgPackCxx_MsgPack_Encode);

}  // namespace

BENCHMARK_MAIN();
