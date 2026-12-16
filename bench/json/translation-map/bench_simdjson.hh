#pragma once

#include <simdjson.h>

#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>

#include "consume.hh"

namespace hosq_bench::json_cases::translation_map {

struct Simdjson {
  struct Result {
    simdjson::dom::parser parser;
    simdjson::dom::element root;

    explicit Result(std::string_view wire) {
      if (auto ec = parser.parse(wire.data(), wire.size(), true).get(root))
        throw std::runtime_error(simdjson::error_message(ec));
    }
  };

  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = Result(wire);
      consume(state, result);
    }
  }

  static auto to_json(const Result& doc) {
    return nlohmann::json::parse(simdjson::minify(doc.root));
  }
};

}  // namespace hosq_bench::json_cases::translation_map
