#pragma once

#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>
#include <utility>

#include "consume.hh"

namespace hosq_bench::toml_cases::translation_map {

struct NativeToml {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = toml::parse(wire);
      consume(state, result);
    }
  }

  static auto to_json(const toml::table& doc) {
    std::ostringstream stream;
    stream << toml::json_formatter{doc};
    return nlohmann::json::parse(stream.str());
  }

  static void write_target(auto& state, const toml::table& doc) {
    for (auto _ : state) {
      std::string out;
      std::ostringstream stream;
      stream << doc;
      out = std::move(stream).str();
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view bytes) -> toml::table { return toml::parse(bytes); }
};

}  // namespace hosq_bench::toml_cases::translation_map
