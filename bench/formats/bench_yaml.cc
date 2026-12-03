#include <benchmark/benchmark.h>
#include <yaml-cpp/yaml.h>

#include <ryml.hpp>
#include <ryml_std.hpp>
#include <string>

#include "hosq/yaml/reader.hh"
#include "hosq/yaml/writer.hh"
#include "workload.hh"

namespace {
using namespace hosq_bench;

const PlainDoc kPlain = make_plain_doc();
const HosqDoc kHosq = make_hosq_doc(kPlain);
const std::uint64_t kExpected = checksum(kPlain);
const std::string kYamlInput = encode_fixture<hosq::yaml::Writer<>>(kHosq);

auto decode_ryml(std::string_view input) -> PlainDoc {
  const ryml::Tree tree =
      ryml::parse_in_arena(ryml::csubstr(input.data(), input.size()));
  const ryml::ConstNodeRef root = tree.crootref();
  const ryml::ConstNodeRef arr = root["records"];
  PlainDoc doc;
  doc.records.reserve(arr.num_children());
  for (const ryml::ConstNodeRef elem : arr.children()) {
    PlainRecord r;
    elem["id"] >> r.id;
    elem["name"] >> r.name;
    elem["count"] >> r.count;
    elem["ratio"] >> r.ratio;
    elem["active"] >> r.active;
    const ryml::ConstNodeRef scores = elem["scores"];
    r.scores.reserve(scores.num_children());
    for (const ryml::ConstNodeRef s : scores.children()) {
      std::int64_t v = 0;
      s >> v;
      r.scores.push_back(v);
    }
    doc.records.push_back(std::move(r));
  }
  return doc;
}

auto encode_ryml(const PlainDoc& doc, ryml::Tree& tree, std::string& out)
    -> std::size_t {
  tree.clear();
  tree.clear_arena();
  ryml::NodeRef root = tree.rootref();
  root |= ryml::MAP;
  ryml::NodeRef records = root["records"];
  records |= ryml::SEQ;
  for (const auto& r : doc.records) {
    ryml::NodeRef elem = records.append_child();
    elem |= ryml::MAP;
    elem["active"] << r.active;
    elem["count"] << r.count;
    elem["id"] << r.id;
    elem["name"] << r.name;
    elem["ratio"] << r.ratio;
    ryml::NodeRef scores = elem["scores"];
    scores |= ryml::SEQ;
    for (auto s : r.scores) scores.append_child() << s;
  }
  ryml::emitrs_yaml(tree, &out);
  return out.size();
}

auto decode_yaml_cpp(const std::string& input) -> PlainDoc {
  const YAML::Node root = YAML::Load(input);
  const YAML::Node arr = root["records"];
  PlainDoc doc;
  doc.records.reserve(arr.size());
  for (const auto& elem : arr) {
    PlainRecord r;
    r.id = elem["id"].as<std::uint64_t>();
    r.name = elem["name"].as<std::string>();
    r.count = elem["count"].as<std::int64_t>();
    r.ratio = elem["ratio"].as<double>();
    r.active = elem["active"].as<bool>();
    const auto scores = elem["scores"];
    r.scores.reserve(scores.size());
    for (const auto& s : scores) r.scores.push_back(s.as<std::int64_t>());
    doc.records.push_back(std::move(r));
  }
  return doc;
}

auto encode_yaml_cpp(const PlainDoc& doc) -> std::string {
  YAML::Emitter out;
  out << YAML::BeginMap << YAML::Key << "records" << YAML::Value
      << YAML::BeginSeq;
  for (const auto& r : doc.records) {
    out << YAML::BeginMap;
    out << YAML::Key << "active" << YAML::Value << r.active;
    out << YAML::Key << "count" << YAML::Value << r.count;
    out << YAML::Key << "id" << YAML::Value << r.id;
    out << YAML::Key << "name" << YAML::Value << r.name;
    out << YAML::Key << "ratio" << YAML::Value << r.ratio;
    out << YAML::Key << "scores" << YAML::Value << YAML::BeginSeq;
    for (auto s : r.scores) out << s;
    out << YAML::EndSeq << YAML::EndMap;
  }
  out << YAML::EndSeq << YAML::EndMap;
  return std::string(out.c_str(), out.size());
}

void BM_Hosq_Yaml_Decode(benchmark::State& state) {
  {
    HosqDoc check;
    if (hosq::parse<hosq::yaml::Reader<>>(check, kYamlInput)) std::abort();
    require_checksum("hosq yaml decode", checksum(check), kExpected);
  }
  for (auto _ : state) {
    HosqDoc doc;
    const auto err = hosq::parse<hosq::yaml::Reader<>>(doc, kYamlInput);
    if (err) std::abort();
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_RapidYaml_Yaml_Decode(benchmark::State& state) {
  require_checksum("ryml decode", checksum(decode_ryml(kYamlInput)), kExpected);
  for (auto _ : state) {
    auto doc = decode_ryml(kYamlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_YamlCpp_Yaml_Decode(benchmark::State& state) {
  require_checksum("yaml-cpp decode", checksum(decode_yaml_cpp(kYamlInput)),
                   kExpected);
  for (auto _ : state) {
    auto doc = decode_yaml_cpp(kYamlInput);
    benchmark::DoNotOptimize(doc);
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(kYamlInput.size()));
}

void BM_Hosq_Yaml_Encode(benchmark::State& state) {
  std::string out;
  out.reserve(kYamlInput.size());
  {
    hosq::yaml::Writer<> w(out);
    if (!hosq::encode_into(kHosq, w)) std::abort();
    HosqDoc check;
    if (hosq::parse<hosq::yaml::Reader<>>(check, out)) std::abort();
    require_checksum("hosq yaml encode", checksum(check), kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    out.clear();
    hosq::yaml::Writer<> writer(out);
    if (!hosq::encode_into(kHosq, writer)) std::abort();
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_RapidYaml_Yaml_Encode(benchmark::State& state) {
  ryml::Tree tree;
  std::string out;
  out.reserve(kYamlInput.size());
  encode_ryml(kPlain, tree, out);
  require_checksum("ryml encode", checksum(decode_ryml(out)), kExpected);
  std::size_t bytes = 0;
  for (auto _ : state) {
    bytes = encode_ryml(kPlain, tree, out);
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

void BM_YamlCpp_Yaml_Encode(benchmark::State& state) {
  {
    auto check_wire = encode_yaml_cpp(kPlain);
    require_checksum("yaml-cpp encode", checksum(decode_ryml(check_wire)),
                     kExpected);
  }
  std::size_t bytes = 0;
  for (auto _ : state) {
    auto out = encode_yaml_cpp(kPlain);
    bytes = out.size();
    benchmark::DoNotOptimize(out.data());
  }
  state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) *
                          static_cast<std::int64_t>(bytes));
}

BENCHMARK(BM_Hosq_Yaml_Decode);
BENCHMARK(BM_RapidYaml_Yaml_Decode);
BENCHMARK(BM_YamlCpp_Yaml_Decode);
BENCHMARK(BM_Hosq_Yaml_Encode);
BENCHMARK(BM_RapidYaml_Yaml_Encode);
BENCHMARK(BM_YamlCpp_Yaml_Encode);

}  // namespace

BENCHMARK_MAIN();
