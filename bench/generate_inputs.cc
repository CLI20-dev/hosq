#include <filesystem>
#include <fstream>
#include <iostream>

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
void generate(const std::filesystem::path& root, std::string_view format) {
  for (const auto& spec : hosq_bench::case_specs) {
    const auto path =
        root / format / spec.name / ("input." + std::string(format));
    std::filesystem::create_directories(path.parent_path());
    const auto wire = hosq_bench::make_wire<Writer>(spec.make(), 0);
    std::ofstream output;
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.open(path, std::ios::binary);
    output.write(wire.data(), static_cast<std::streamsize>(wire.size()));
    output.close();
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "Usage: generate_inputs <bench/read directory>\n";
    return 2;
  }
  generate<hosq::json::Writer<>>(argv[1], "json");
  generate<hosq::toml::Writer<>>(argv[1], "toml");
  generate<hosq::yaml::Writer<>>(argv[1], "yaml");
  generate<hosq::msgpack::Writer<>>(argv[1], "msgpack");
  generate<hosq::cbor::Writer<>>(argv[1], "cbor");
  generate<hosq::bson::Writer<>>(argv[1], "bson");
  generate<hosq::flexbuffers::Writer<>>(argv[1], "flexbuffers");
}
