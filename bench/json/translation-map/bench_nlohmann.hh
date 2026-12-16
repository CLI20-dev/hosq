#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

#include "consume.hh"

namespace hosq_bench::json_cases::translation_map {

struct NativeJson {
  static const auto& to_json(const nlohmann::json& doc) { return doc; }

  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = nlohmann::json::parse(wire);
      consume(state, result);
    }
  }

  static void write_target(auto& state, const nlohmann::json& doc) {
    for (auto _ : state) {
      auto out = doc.dump();
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view bytes) { return nlohmann::json::parse(bytes); }
};

}  // namespace hosq_bench::json_cases::translation_map
