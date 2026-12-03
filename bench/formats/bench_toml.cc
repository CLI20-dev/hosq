#include <benchmark/benchmark.h>

#include <sstream>
#include <string>
#include <toml++/toml.hpp>

#include "hosq/toml/reader.hh"
#include "hosq/toml/writer.hh"
#include "workload.hh"

namespace {
using namespace hosq_bench;

const PlainDoc kPlain = make_plain_doc();
const HosqDoc kHosq = make_hosq_doc(kPlain);
const std::uint64_t kExpected = checksum(kPlain);
const std::string kTomlInput = encode_fixture<hosq::toml::Writer<>>(kHosq);

auto decode_tomlpp(std::string_view input) -> PlainDoc {
  const auto tbl = toml::parse(input);
  PlainDoc doc;
  const auto* arr = tbl["records"].as_array();
  doc.records.reserve(arr->size());
  for (const auto& elem : *arr) {
    const auto* obj = elem.as_table();
    PlainRecord r;
    r.id = static_cast<std::uint64_t>((*obj)["id"].value_or<std::int64_t>(0));
    r.name = (*obj)["name"].value_or<std::string>("");
    r.count = (*obj)["count"].value_or<std::int64_t>(0);
    r.ratio = (*obj)["ratio"].value_or<double>(0.0);
    r.active = (*obj)["active"].value_or<bool>(false);
    if (const auto* scores = (*obj)["scores"].as_array()) {
      r.scores.reserve(scores->size());
      for (const auto& s : *scores)
        r.scores.push_back(s.value_or<std::int64_t>(0));
    }
    doc.records.push_back(std::move(r));
  }
  return doc;
}

auto encode_tomlpp(const PlainDoc& doc) -> std::string {
  toml::table root;
  toml::array records;
  for (const auto& r : doc.records) {
    toml::table obj;
    obj.insert("active", r.active);
    obj.insert("count", r.count);
    obj.insert("id", static_cast<std::int64_t>(r.id));
    obj.insert("name", r.name);
    obj.insert("ratio", r.ratio);
    toml::array scores;
    for (auto s : r.scores) scores.push_back(s);
    obj.insert("scores", std::move(scores));
    records.push_back(std::move(obj));
  }
  root.insert("records", std::move(records));
  std::ostringstream oss;
  oss << root;
  return oss.str();
}

void BM_Hosq_Toml_Decode(benchmark::State& state) {
  {
    HosqDoc check;
    if (hosq::parse<hosq::toml::Reader<>>(check, kTomlInput)) std::abort();
    require_checksum("hosq toml decode", checksum(check), kExpected);
  }
  for (auto _ : state) {
    HosqDoc doc;
    const auto err = hosq::parse<hosq::toml::Reader<>>(doc, kTomlInput);
    if (err) std::abort();
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kTomlInput.size()));
}

void BM_Tomlpp_Toml_Decode(benchmark::State& state) {
  require_checksum("toml++ decode", checksum(decode_tomlpp(kTomlInput)),
                   kExpected);
  for (auto _ : state) {
    auto doc = decode_tomlpp(kTomlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kTomlInput.size()));
}

void BM_Hosq_Toml_Encode(benchmark::State& state) {
  {
    std::string check_wire;
    hosq::toml::Writer<> w(check_wire);
    if (!hosq::encode_into(kHosq, w)) std::abort();
    HosqDoc check;
    if (hosq::parse<hosq::toml::Reader<>>(check, check_wire)) std::abort();
    require_checksum("hosq toml encode", checksum(check), kExpected);
  }
  std::string out;
  out.reserve(kTomlInput.size());
  std::size_t bytes = 0;
  for (auto _ : state) {
    out.clear();
    hosq::toml::Writer<> writer(out);
    if (!hosq::encode_into(kHosq, writer)) std::abort();
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_Tomlpp_Toml_Encode(benchmark::State& state) {
  {
    auto check_wire = encode_tomlpp(kPlain);
    require_checksum("toml++ encode", checksum(decode_tomlpp(check_wire)),
                     kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    auto out = encode_tomlpp(kPlain);
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Hosq_Toml_Decode);
BENCHMARK(BM_Tomlpp_Toml_Decode);
BENCHMARK(BM_Hosq_Toml_Encode);
BENCHMARK(BM_Tomlpp_Toml_Encode);

}  // namespace

BENCHMARK_MAIN();
