#pragma once

#include <benchmark/benchmark.h>

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "read/benchmark.hh"
#include "write/benchmark.hh"

namespace hosq_bench {

struct ReadCase {
  std::string_view name;
  void (*register_reads)(const Input&);
};

template <class Codec, class Reference>
void register_read(const Input& input, std::string_view name) {
  benchmark::RegisterBenchmark(
      (input.name + "/read-fresh/" + std::string(name)).c_str(),
      read_fresh<Codec, Reference>, std::cref(input))
      ->Unit(benchmark::kMicrosecond);
}

template <class Codec, class Reference>
void register_write(const Input& input, std::string_view name) {
  benchmark::RegisterBenchmark(
      (input.name + "/write-fresh/" + std::string(name)).c_str(),
      write_fresh<Codec, Reference>, std::cref(input))
      ->Unit(benchmark::kMicrosecond);
}

inline auto read_fixture(const std::filesystem::path& path) -> std::string {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) throw std::runtime_error("Cannot open " + path.string());
  stream.exceptions(std::ios::badbit | std::ios::failbit);
  std::string wire(static_cast<std::size_t>(stream.tellg()), '\0');
  stream.seekg(0);
  stream.read(wire.data(), static_cast<std::streamsize>(wire.size()));
  return wire;
}

inline void record_wire_context(std::string_view name, std::string_view wire) {
  std::uint64_t digest = 14695981039346656037ULL;
  for (const unsigned char byte : wire) {
    digest ^= byte;
    digest *= 1099511628211ULL;
  }
  benchmark::AddCustomContext("bytes-" + std::string(name),
                              std::to_string(wire.size()));
  benchmark::AddCustomContext("wire-" + std::string(name),
                              std::to_string(digest));
}

template <class Writer, class Reference,
          class RegisterWrites = void (*)(const Input&),
          class RegisterWorkloads = void (*)(std::optional<std::uint32_t>)>
int run_suite(
    int argc, char** argv, std::string_view format,
    std::initializer_list<ReadCase> cases,
    RegisterWrites register_writes = [](const Input&) {},
    RegisterWorkloads register_workloads = [](std::optional<std::uint32_t>) {}) {
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  std::optional<std::uint32_t> seed;
  if (const char* value = std::getenv("HOSQ_BENCH_SEED")) {
    const std::string_view text(value);
    const auto end = text.data() + text.size();
    const auto res = std::from_chars(text.data(), end, seed.emplace());
    if (res.ec != std::errc{} || res.ptr != end) {
      std::cerr << "Invalid HOSQ_BENCH_SEED\n";
      return 1;
    }
  }
  std::vector<Input> inputs;
  inputs.reserve(cases.size());
  for (const auto& spec : cases) {
    const auto path = std::filesystem::path(HOSQ_BENCH_READ_DIR) / format /
                      spec.name / ("input." + std::string(format));
    auto wire = read_fixture(path);
    auto plain = Reference::records(Reference::read(wire));
    if (seed) wire = make_wire<Writer>(plain, *seed);
    record_wire_context(spec.name, wire);
    auto& input = inputs.emplace_back(std::string(spec.name), std::move(plain),
                                      std::move(wire));
    spec.register_reads(input);
    register_writes(input);
  }
  register_workloads(seed);
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}

}  // namespace hosq_bench
