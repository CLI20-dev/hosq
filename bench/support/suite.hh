#pragma once

#include <benchmark/benchmark.h>

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "input.hh"

namespace hosq_bench {

// Set up the write model once, before the timed loop.
template <class Codec>
auto prepare_write(std::string_view wire, const auto& source) {
  if constexpr (requires { Codec::prepare(source); })
    return Codec::prepare(source);
  else
    return Codec::read_target(wire);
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

inline auto fixture_root() -> std::filesystem::path {
  if (const auto* dir = std::getenv("HOSQ_BENCH_INPUTS")) return dir;
  return HOSQ_BENCH_READ_DIR;
}

inline auto read_case_input(const std::filesystem::path& fixture)
    -> std::string {
#ifdef HOSQ_CASE_INPUT
  if (!std::getenv("HOSQ_BENCH_INPUTS") &&
      std::filesystem::exists(HOSQ_CASE_INPUT))
    return read_fixture(HOSQ_CASE_INPUT);
#endif
  return read_fixture(fixture);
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

struct InputOrder {
  bool regenerate = false;
  std::optional<std::uint32_t> seed;
};

inline int run_suite(int argc, char** argv,
                     std::initializer_list<void (*)(InputOrder)> cases) {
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
  const auto* order = std::getenv("HOSQ_BENCH_ORDER");
  if (order) {
    if (std::string_view(order) == "shuffled") {
      if (!seed) seed = 0;
    } else if (std::string_view(order) != "ordered" || seed) {
      std::cerr << "Choose ordered (without a seed) or shuffled.\n";
      return 1;
    }
  }
  benchmark::AddCustomContext("key-order", seed    ? "shuffled"
                                           : order ? "ordered"
                                                   : "file");
  if (seed) benchmark::AddCustomContext("seed", std::to_string(*seed));
  for (auto add : cases) add({order != nullptr || seed.has_value(), seed});
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}

}  // namespace hosq_bench
