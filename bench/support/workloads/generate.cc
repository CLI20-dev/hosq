#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>

#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/format/yaml/writer.hh"
#include "workloads/wire.hh"
#include "workloads/yaml_fixture.hh"

using namespace hosq_bench::workloads;

template <class Writer>
void generate(const std::filesystem::path& root, std::string_view fmt, std::string_view name,
              const Json& doc) {
  const auto path = fixture_path(root, fmt, name);
  std::filesystem::create_directories(path.parent_path());
  std::ofstream stream;
  stream.exceptions(std::ios::badbit | std::ios::failbit);
  stream.open(path, std::ios::binary);
  stream << encode_fixture<Writer>(doc);
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path root = argv[1];
  const bool shuffle = std::string_view(argv[2]) == "--seed";
  const bool ordered = std::string_view(argv[2]) == "--ordered";
  if ((ordered && argc < 4) || (shuffle && argc < 5)) return 2;
  const auto seed = shuffle ? std::stoul(argv[3]) : 0;
  for (int i = shuffle ? 4 : ordered ? 3 : 2; i < argc; ++i) {
    const std::string_view name = argv[i];
    auto doc = Json::parse(std::ifstream(fixture_path(root, "json", name)));
    if (shuffle || ordered) {
      std::mt19937 rng(seed);
      if (shuffle) doc = shuffled(doc, rng);
      generate<hosq::json::Writer<>>(root, "json", name, doc);
    }
    if (name == "natural-earth") normalize_land_numbers(doc);
    generate<hosq::bson::Writer<>>(root, "bson", name, doc);
    generate<hosq::cbor::Writer<>>(root, "cbor", name, doc);
    generate<hosq::flexbuffers::Writer<>>(root, "flexbuffers", name, doc);
    generate<hosq::msgpack::Writer<>>(root, "msgpack", name, doc);
    generate<hosq::toml::Writer<>>(root, "toml", name, doc);
    generate<hosq::yaml::Writer<>>(root, "yaml", name, doc);
  }
}
