#pragma once

#include <iterator>
#include <random>
#include <string>
#include <string_view>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto long_ascii() -> PlainDoc {
  auto out = mixed_types();
  constexpr std::size_t kTextBytes = 4096;
  // Variable-length log entries with no bytes that require JSON escaping.
  constexpr std::string_view sites[] = {
      "harbor", "summit", "delta",     "east pier", "cedar",
      "ridge",  "lake",   "canal",     "west bank", "orchard",
      "meadow", "bridge", "north gate"};
  constexpr std::string_view events[] = {
      "received", "queued",  "archived", "verified", "merged",  "replayed",
      "sampled",  "checked", "exported", "imported", "indexed", "stored"};
  constexpr std::string_view items[] = {
      "readings", "profiles", "images",  "measurements", "reports", "tiles",
      "frames",   "traces",   "samples", "updates",      "signals", "batches"};
  std::mt19937 rng(0x912f8c63u);
  const auto pick = [&](const auto& list) {
    return list[rng() % std::size(list)];
  };
  for (auto& row : out.records) {
    auto& name = row.name;
    name.clear();
    name.reserve(kTextBytes + 100);
    while (name.size() < kTextBytes) {
      name += pick(sites);
      name += "-" + std::to_string(rng() % 1000) + " ";
      name += pick(events);
      name += " " + std::to_string(1 + rng() % 5000) + " ";
      name += pick(items);
      if (rng() % 2) {
        name += " from ";
        name += pick(sites);
      }
      name += " in " + std::to_string(1 + rng() % 2000) + " ms. ";
    }
    name.resize(kTextBytes);
  }
  return out;
}

}  // namespace hosq_bench
