#pragma once

#include <nlohmann/json.hpp>
#include <ryml.hpp>
#include <ryml_std.hpp>
#include <string>
#include <string_view>

#include "consume.hh"

namespace hosq_bench::yaml_cases::translation_map {

struct NativeYaml {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = ryml::parse_in_arena(ryml::csubstr(wire.data(), wire.size()));
      consume(state, result);
    }
  }

  static auto to_json(const ryml::Tree& doc) {
    return nlohmann::json::parse(ryml::emitrs_json<std::string>(doc));
  }

  static void write_target(auto& state, const ryml::Tree& doc) {
    for (auto _ : state) {
      std::string out;
      ryml::emitrs_yaml(doc, &out);
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view bytes) {
    return ryml::parse_in_arena(ryml::csubstr(bytes.data(), bytes.size()));
  }
};

}  // namespace hosq_bench::yaml_cases::translation_map
