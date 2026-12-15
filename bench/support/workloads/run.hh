#pragma once

#include <benchmark/benchmark.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "hosq/format/json/writer.hh"
#include "suite.hh"
#include "workloads/wire.hh"

namespace hosq_bench::workloads {

struct DocumentInput {
  std::string wire;
  nlohmann::json expected;
};

template <class Writer, class Reference = void>
auto load(std::string_view name, std::string_view fmt,
          std::optional<std::uint32_t> seed) {
  const std::filesystem::path root = HOSQ_BENCH_READ_DIR;
  const auto path = fixture_path(root, fmt, name);
  auto wire = read_case_input(path);
  auto source = Json::parse(
      fmt == "json" ? wire : read_fixture(fixture_path(root, "json", name)));
#ifdef HOSQ_CASE_INPUT
  // Retain canonical key order for seeded runs on the original fixture.
  if (fmt != "json" && wire != read_fixture(path)) {
    source = Reference::semantic(Reference::read(wire));
  }
#endif
  if (seed) {
    std::mt19937 rng(*seed);
    auto ordered = shuffled(source, rng);
    if (fmt != "json" && name == "natural-earth")
      normalize_land_numbers(ordered);
    wire = encode_fixture<Writer>(ordered);
  }
  record_wire_context(name, wire);
  return std::make_shared<const DocumentInput>(
      DocumentInput{std::move(wire), source});
}

template <class R, class W, class Doc>
struct HosqModel : HosqCodec<R, W, Doc> {
  static auto semantic(const hosq::Document<Doc>& doc) {
    std::string bytes;
    if (auto error = hosq::dump<hosq::json::Writer<>>(*doc, bytes))
      throw std::runtime_error(std::string(error.detail));
    return nlohmann::json::parse(bytes);
  }
};

struct StringBuffer {
  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

}  // namespace hosq_bench::workloads
