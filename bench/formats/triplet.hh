#pragma once

#include <benchmark/benchmark.h>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "workload.hh"

namespace hosq_bench {

struct BenchmarkCase {
  std::string name;
  PlainDoc plain;
  std::string wire;
  std::size_t reserve_bytes;
};

namespace triplet_detail {
inline auto make_values(std::string_view name) -> PlainDoc {
  auto out = make_plain_doc();
  std::mt19937 rng(3879);
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& row = out.records[i];
    if (name == "sparse-short") {
      row.scores.resize(i % 3 == 0 ? 1 + (i / 3) % 4 : 0);
      for (auto& score : row.scores)
        score = static_cast<std::int64_t>(rng() % 256) - 128;
      row.samples.resize(i % 4 == 0 ? 1 + i % 3 : 0);
    } else if (name == "long-mixed64") {
      row.scores.resize(i % 8 == 0 ? 128 + rng() % 257 : rng() % 9);
      for (std::size_t j = 0; j < row.scores.size(); ++j) {
        auto& v = row.scores[j];
        const auto low = static_cast<std::int64_t>(rng());
        switch ((i + j) % 4) {
          case 0:
            v = low % 256 - 128;
            break;
          case 1:
            v = low % 65536 - 32768;
            break;
          case 2:
            v = low - 2147483648LL;
            break;
          case 3:
            v = i % 2 == 0
                    ? std::numeric_limits<std::int64_t>::min() + low
                    : std::numeric_limits<std::int64_t>::max() - low;
            break;
        }
      }
    } else if (name == "escaped-text") {
      const auto stem = row.name;
      for (std::size_t j = 0; j < 4 + i % 7; ++j)
        row.name += " 観測 α \""+ stem + "\" \\data/";
    }
  }
  return out;
}

template <class Field>
auto field_value(const Field& field) -> decltype(auto) {
  const auto& value = *field;
  if constexpr (requires { value.has_value(); }) {
    if (!value.has_value()) std::abort();
    return value.value();
  } else {
    return (value);
  }
}

inline auto matches_row(const PlainRecord& a, const PlainRecord& b) -> bool {
  return a.id == b.id && a.name == b.name && a.count == b.count &&
         a.ratio == b.ratio && a.active == b.active && a.scores == b.scores &&
         a.samples == b.samples;
}

template <class Doc>
auto matches(const Doc& actual, const PlainDoc& expected) -> bool {
  const auto& values = [&]() -> decltype(auto) {
    if constexpr (std::same_as<Doc, PlainDoc>) return (actual.records);
    else return field_value(actual.records);
  }();
  if (values.size() != expected.records.size()) return false;
  for (std::size_t i = 0; i < values.size(); ++i) {
    const auto& a = values[i];
    const auto& b = expected.records[i];
    if constexpr (std::same_as<Doc, PlainDoc>) {
      if (!matches_row(a, b)) return false;
    } else {
      if (field_value(a.id) != b.id || field_value(a.name) != b.name ||
          field_value(a.count) != b.count || field_value(a.ratio) != b.ratio ||
          field_value(a.active) != b.active || field_value(a.scores) != b.scores ||
          field_value(a.samples) != b.samples)
        return false;
    }
  }
  return true;
}

inline void check(bool good, std::string_view lib, std::string_view label,
                  std::string_view mode) {
  if (good) return;
  std::cerr << label << '/' << mode << '/' << lib << ": value mismatch\n";
  std::abort();
}

template <class Codec>
void read_fresh(benchmark::State& state, const BenchmarkCase& input,
                std::string_view lib) {
  check(matches(Codec::read(input.wire), input.plain), lib, input.name,
        "read-fresh");
  for (auto _ : state) {
    auto value = Codec::read(input.wire);
    benchmark::DoNotOptimize(value);
  }
  state.SetBytesProcessed(state.iterations() *
                          static_cast<std::int64_t>(input.wire.size()));
}

template <class Codec, bool Reserved>
void write_records(benchmark::State& state, const BenchmarkCase& input,
                   std::string_view lib) {
  const auto model = Codec::prepare(input.plain);
  const auto capacity = Reserved ? input.reserve_bytes : 0U;
  auto output = Codec::make_buffer(capacity);
  Codec::write(model, output);
  const auto initial = Codec::bytes(output);
  const auto count = initial.size();
  check(matches(Codec::read(initial), input.plain), lib, input.name,
        Reserved ? "write-reserved" : "write-fresh");
  for (auto _ : state) {
    if constexpr (Reserved) {
      Codec::write(model, output);
      benchmark::DoNotOptimize(Codec::bytes(output).data());
    } else {
      auto fresh = Codec::make_buffer(0);
      Codec::write(model, fresh);
      benchmark::DoNotOptimize(Codec::bytes(fresh).data());
    }
    benchmark::ClobberMemory();
  }
  state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(count));
}
}  // namespace triplet_detail

template <class Source>
auto make_cases(std::string_view fixed_wire) -> std::vector<BenchmarkCase> {
  std::vector<BenchmarkCase> out;
  out.push_back({"mixed-types", make_plain_doc(), std::string(fixed_wire),
                 fixed_wire.size() * 2 + 4096});
  for (const std::string_view name :
       {"sparse-short", "long-mixed64", "escaped-text"}) {
    auto plain = triplet_detail::make_values(name);
    const auto model = Source::prepare(plain);
    auto buffer = Source::make_buffer(0);
    Source::write(model, buffer);
    const auto wire = Source::bytes(buffer);
    out.push_back({std::string(name), std::move(plain), std::string(wire),
                   wire.size() * 2 + 4096});
  }
  return out;
}

template <class Codec>
void register_cases(const std::vector<BenchmarkCase>& cases, std::string_view name) {
  for (const auto& input : cases) {
    const auto register_mode = [&](std::string_view mode, auto run) {
      auto label = input.name + "/" + std::string(mode) + "/" + std::string(name);
      benchmark::RegisterBenchmark(label.c_str(), run, &input, name)
          ->Unit(benchmark::kMicrosecond);
    };
    register_mode("read-fresh", [](benchmark::State& state,
                                   const BenchmarkCase* input,
                                   std::string_view lib) {
      triplet_detail::read_fresh<Codec>(state, *input, lib);
    });
    register_mode("write-fresh", [](benchmark::State& state,
                                    const BenchmarkCase* input,
                                    std::string_view lib) {
      triplet_detail::write_records<Codec, false>(state, *input, lib);
    });
    if constexpr (Codec::supports_reserve) {
      register_mode("write-reserved", [](benchmark::State& state,
                                         const BenchmarkCase* input,
                                         std::string_view lib) {
        triplet_detail::write_records<Codec, true>(state, *input, lib);
      });
    }
  }
}

}  // namespace hosq_bench
