#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>

#include "case_registry.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/format/yaml/writer.hh"
#include "input.hh"

namespace {

template <class Writer>
void generate(const std::filesystem::path& root, std::string_view format,
              std::optional<std::uint32_t> seed) {
  for (const auto& spec : hosq_bench::case_specs) {
    const auto path =
        root / format / spec.name / ("input." + std::string(format));
    std::filesystem::create_directories(path.parent_path());
    const auto wire = hosq_bench::make_wire<Writer>(spec.make(), seed);
    std::ofstream output;
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.open(path, std::ios::binary);
    output.write(wire.data(), static_cast<std::streamsize>(wire.size()));
    output.close();
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) {
    std::cerr << "Usage: generate_inputs <output directory> [seed|ordered]\n";
    return 2;
  }
  std::optional<std::uint32_t> seed = 0;
  if (argc == 3) {
    if (std::string_view(argv[2]) == "ordered")
      seed.reset();
    else
      seed = std::stoul(argv[2]);
  }
  generate<hosq::json::Writer<>>(argv[1], "json", seed);
  generate<hosq::toml::Writer<>>(argv[1], "toml", seed);
  generate<hosq::yaml::Writer<>>(argv[1], "yaml", seed);
  generate<hosq::msgpack::Writer<>>(argv[1], "msgpack", seed);
  generate<hosq::cbor::Writer<>>(argv[1], "cbor", seed);
  generate<hosq::bson::Writer<>>(argv[1], "bson", seed);
  generate<hosq::flexbuffers::Writer<>>(argv[1], "flexbuffers", seed);
}
