#include <benchmark/benchmark.h>
#include <cbor.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/cbor/reader.hh"
#include "hosq/cbor/writer.hh"
#include "workload.hh"

namespace {

using hosq_bench::checksum;
using hosq_bench::HosqDoc;
using hosq_bench::PlainDoc;
using hosq_bench::PlainRecord;

struct Fixture {
  PlainDoc plain = hosq_bench::make_plain_doc();
  HosqDoc hosq_doc = hosq_bench::make_hosq_doc(plain);
  std::string wire = hosq_bench::encode_fixture<hosq::cbor::Writer<>>(hosq_doc);
  std::uint64_t expected_checksum = checksum(plain);
};

auto fixture() -> const Fixture& {
  static const Fixture f;
  return f;
}

auto decode_hosq(std::string_view wire) -> HosqDoc {
  HosqDoc out;
  if (auto err = hosq::decode_into<hosq::cbor::Reader<>>(out, wire)) {
    std::cerr << "HOSQ CBOR decode failed: " << err.detail << "\n";
    std::abort();
  }
  return out;
}

auto encode_hosq(const HosqDoc& doc, std::string& out) -> std::size_t {
  out.clear();
  hosq::cbor::Writer<> writer(out);
  if (!hosq::encode_into(doc, writer)) {
    std::cerr << "HOSQ CBOR encode failed: " << writer.error().detail << "\n";
    std::abort();
  }
  return out.size();
}

auto cbor_as_int64(const cbor_item_t* item) -> std::int64_t {
  if (cbor_isa_uint(item)) {
    return static_cast<std::int64_t>(cbor_get_int(item));
  }
  if (cbor_isa_negint(item)) {
    return -1 - static_cast<std::int64_t>(cbor_get_int(item));
  }
  std::abort();
}

auto cbor_as_string_view(const cbor_item_t* item) -> std::string_view {
  return {reinterpret_cast<const char*>(cbor_string_handle(item)),
          cbor_string_length(item)};
}

auto decode_libcbor(std::string_view wire) -> PlainDoc {
  cbor_load_result result{};
  cbor_item_t* root = cbor_load(reinterpret_cast<const cbor_data>(wire.data()),
                                wire.size(), &result);
  if (root == nullptr || result.error.code != CBOR_ERR_NONE ||
      !cbor_isa_map(root)) {
    std::cerr << "libcbor decode failed\n";
    std::abort();
  }

  PlainDoc doc;
  const std::size_t map_size = cbor_map_size(root);
  const cbor_pair* pairs = cbor_map_handle(root);
  for (std::size_t i = 0; i < map_size; ++i) {
    if (cbor_as_string_view(pairs[i].key) != "records") continue;
    cbor_item_t* arr = pairs[i].value;
    const std::size_t n = cbor_array_size(arr);
    doc.records.reserve(n);
    cbor_item_t** elems = cbor_array_handle(arr);
    for (std::size_t j = 0; j < n; ++j) {
      PlainRecord r;
      cbor_item_t* rec = elems[j];
      const std::size_t rsize = cbor_map_size(rec);
      const cbor_pair* rpairs = cbor_map_handle(rec);
      for (std::size_t k = 0; k < rsize; ++k) {
        auto key = cbor_as_string_view(rpairs[k].key);
        cbor_item_t* val = rpairs[k].value;
        if (key == "id") {
          r.id = cbor_get_int(val);
        } else if (key == "name") {
          auto sv = cbor_as_string_view(val);
          r.name.assign(sv.data(), sv.size());
        } else if (key == "count") {
          r.count = cbor_as_int64(val);
        } else if (key == "ratio") {
          r.ratio = cbor_float_get_float(val);
        } else if (key == "active") {
          r.active = cbor_get_bool(val);
        } else if (key == "scores") {
          const std::size_t sn = cbor_array_size(val);
          r.scores.reserve(sn);
          cbor_item_t** selems = cbor_array_handle(val);
          for (std::size_t s = 0; s < sn; ++s) {
            r.scores.push_back(cbor_as_int64(selems[s]));
          }
        }
      }
      doc.records.push_back(std::move(r));
    }
  }

  cbor_decref(&root);
  return doc;
}

auto build_cbor_int64(std::int64_t val) -> cbor_item_t* {
  if (val >= 0) {
    return cbor_build_uint64(static_cast<std::uint64_t>(val));
  }
  return cbor_build_negint64(static_cast<std::uint64_t>(-(val + 1)));
}

auto encode_libcbor(const PlainDoc& doc, std::vector<unsigned char>& out)
    -> std::size_t {
  cbor_item_t* root = cbor_new_definite_map(1);
  cbor_item_t* arr = cbor_new_definite_array(doc.records.size());
  for (const auto& r : doc.records) {
    cbor_item_t* rec = cbor_new_definite_map(6);
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("active")),
                            cbor_move(cbor_build_bool(r.active))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("count")),
                            cbor_move(build_cbor_int64(r.count))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("id")),
                            cbor_move(cbor_build_uint64(r.id))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("name")),
                            cbor_move(cbor_build_stringn(r.name.data(),
                                                         r.name.size()))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("ratio")),
                            cbor_move(cbor_build_float8(r.ratio))})) {
      std::abort();
    }
    cbor_item_t* scores = cbor_new_definite_array(r.scores.size());
    for (auto s : r.scores) {
      if (!cbor_array_push(scores, cbor_move(build_cbor_int64(s)))) {
        std::abort();
      }
    }
    if (!cbor_map_add(
            rec, {cbor_move(cbor_build_string("scores")), cbor_move(scores)})) {
      std::abort();
    }
    if (!cbor_array_push(arr, cbor_move(rec))) {
      std::abort();
    }
  }
  if (!cbor_map_add(root,
                    {cbor_move(cbor_build_string("records")), cbor_move(arr)})) {
    std::abort();
  }

  std::size_t len = cbor_serialize(root, out.data(), out.size());
  cbor_decref(&root);
  if (len == 0) std::abort();
  return len;
}

auto decode_nlohmann(std::string_view wire) -> PlainDoc {
  auto j = nlohmann::json::from_cbor(wire.begin(), wire.end());
  PlainDoc doc;
  const auto& recs = j.at("records");
  doc.records.reserve(recs.size());
  for (const auto& elem : recs) {
    PlainRecord r;
    r.id = elem.at("id").get<std::uint64_t>();
    r.name = elem.at("name").get<std::string>();
    r.count = elem.at("count").get<std::int64_t>();
    r.ratio = elem.at("ratio").get<double>();
    r.active = elem.at("active").get<bool>();
    r.scores = elem.at("scores").get<std::vector<std::int64_t>>();
    doc.records.push_back(std::move(r));
  }
  return doc;
}

auto encode_nlohmann(const PlainDoc& doc, std::vector<std::uint8_t>& out)
    -> std::size_t {
  out.clear();
  nlohmann::json recs = nlohmann::json::array();
  for (const auto& r : doc.records) {
    recs.push_back({
        {"id", r.id},
        {"name", r.name},
        {"count", r.count},
        {"ratio", r.ratio},
        {"active", r.active},
        {"scores", r.scores},
    });
  }
  nlohmann::json root = {{"records", std::move(recs)}};
  nlohmann::json::to_cbor(root, out);
  return out.size();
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

BENCHMARK(BM_Hosq_Cbor_Decode);
BENCHMARK(BM_Libcbor_Cbor_Decode);
BENCHMARK(BM_Nlohmann_Cbor_Decode);
BENCHMARK(BM_Hosq_Cbor_Encode);
BENCHMARK(BM_Libcbor_Cbor_Encode);
BENCHMARK(BM_Nlohmann_Cbor_Encode);

}  // namespace

BENCHMARK_MAIN();
