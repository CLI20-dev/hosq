#include <benchmark/benchmark.h>
#include <simdjson.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "study_hosq.hh"
#include "study_yyjson.hh"
#include "verify/nlohmann.hh"
#include "workloads/run.hh"

#ifdef HOSQ_JSON_DOM_NATIVE_KEYS
#error "The published fresh comparison runs without the JSON JIT"
#endif

namespace {

using namespace hosq_bench;
using Writer = hosq::json::Writer<>;
using Hosq = HosqCodec<hosq::json::Reader<>, Writer, hosq::Dom>;

template <bool Copy>
struct Simd {
  struct Result {
    simdjson::dom::parser parser;
    simdjson::dom::element root;

    explicit Result(std::string_view wire) {
      auto parsed = Copy ? parser.parse(wire.data(), wire.size(), true)
                         : parser.parse_unpadded(wire);
      if (auto ec = std::move(parsed).get(root))
        throw std::runtime_error(simdjson::error_message(ec));
    }
  };

  static auto read(std::string_view wire) { return Result(wire); }

  static auto make_buffer() -> std::string { return {}; }

  static void write(const Result& doc, std::string& out) {
    out = simdjson::minify(doc.root);
  }

  static auto bytes(const std::string& out) -> std::string_view { return out; }
};

template <class Codec>
void add(const std::string& name,
         const std::shared_ptr<const std::string>& wire) {
  // Save one complete decoded result for independent, ordered verification.
  {
    const auto doc = Codec::read(*wire);
    auto out = Codec::make_buffer();
    Codec::write(doc, out);
    std::ofstream(name + ".json", std::ios::binary) << Codec::bytes(out);
  }
  benchmark::RegisterBenchmark(name.c_str(), [wire](benchmark::State& state) {
    for (auto _ : state) {
      auto result = Codec::read(*wire);
      benchmark::DoNotOptimize(result);
    }
  })->Unit(benchmark::kMicrosecond);
}

void add_reuse(const std::string& name,
               const std::shared_ptr<const std::string>& wire) {
  benchmark::RegisterBenchmark(
      (name + "-hosq-reuse").c_str(),
      [wire, name](benchmark::State& state) {
        auto doc = Hosq::read(*wire);
        auto read = [&] {
          doc.reset();
          doc.assign(*wire);
          if (hosq::parse<hosq::json::Reader<>>(doc)) std::abort();
        };
        read();
        std::string out;
        Hosq::write(doc, out);
        std::ofstream(name + "-hosq-reuse.json", std::ios::binary) << out;
        for (auto _ : state) {
          read();
          benchmark::DoNotOptimize(doc);
        }
      })
      ->Unit(benchmark::kMicrosecond);
  for (bool copy : {true, false}) {
    const auto label = name + (copy ? "-simdjson-reuse" : "-simdjson-prepared");
    benchmark::RegisterBenchmark(label.c_str(), [wire, copy, label](
                                                    benchmark::State& state) {
      simdjson::padded_string prepared(*wire);
      simdjson::dom::parser parser;
      simdjson::dom::element root;
      auto read = [&](bool with_copy) {
        auto result = with_copy ? parser.parse(wire->data(), wire->size(), true)
                                : parser.parse(prepared);
        if (std::move(result).get(root)) std::abort();
      };
      read(copy);
      read(copy);
      std::ofstream(label + ".json", std::ios::binary) << simdjson::minify(root);
      if (copy) {
        for (auto _ : state) {
          read(true);
          benchmark::DoNotOptimize(root);
        }
      } else {
        for (auto _ : state) {
          read(false);
          benchmark::DoNotOptimize(root);
        }
      }
    })->Unit(benchmark::kMicrosecond);
  }
}

}  // namespace

int main(int argc, char** argv) {
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  const auto* value = std::getenv("HOSQ_BENCH_SEED");
  if (!value) return 2;
  const auto seed = static_cast<std::uint32_t>(std::stoul(value));
  const bool reuse = std::getenv("HOSQ_COMPARE_REUSE") != nullptr;
  benchmark::AddCustomContext("simdjson", SIMDJSON_VERSION);
  benchmark::AddCustomContext("yyjson", YYJSON_VERSION_STRING);
  benchmark::AddCustomContext("implementation",
                              simdjson::get_active_implementation()->name());
  std::string name, group;
  while (std::cin >> group >> name) {
    std::string bytes;
    if (group == "document") {
      bytes = workloads::load<Writer>(name, "json",
                                      {.regenerate = true, .seed = seed})
                  ->wire;
    } else {
      if (group == "profile") {
        using Ref = json_bench::NlohmannReader;
        const auto path =
            workloads::fixture_path(HOSQ_BENCH_READ_DIR, "json", name);
        bytes = make_wire<Writer>(
            Ref::records(Ref::read_target(read_fixture(path))), seed);
      } else {
        bytes = read_fixture(name + ".json");
      }
      record_wire_context(name, bytes);
    }
    std::ofstream(name + "-input.json", std::ios::binary) << bytes;
    auto wire = std::make_shared<const std::string>(std::move(bytes));
    if (reuse) {
      add_reuse(name, wire);
      continue;
    }
    add<Hosq>(name + "-hosq", wire);
    add<YyjsonCodec>(name + "-yyjson", wire);
    add<Simd<false>>(name + "-simdjson", wire);
    add<Simd<true>>(name + "-simdjson-copy", wire);
  }
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
