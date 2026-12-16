#pragma once

#include <simdjson.h>

#include <stdexcept>
#include <string_view>

#include "bench_nlohmann.hh"

namespace hosq_bench::json_cases::long_escaped {

struct Simdjson {
  struct Result {
    simdjson::dom::parser parser;
    simdjson::dom::element root;

    explicit Result(std::string_view wire) {
      if (auto ec = parser.parse(wire.data(), wire.size(), true).get(root))
        throw std::runtime_error(simdjson::error_message(ec));
    }
  };

  static auto read_target(std::string_view wire) { return Result(wire); }

  static bool matches(const Result& doc, const PlainDoc& expected) {
    return Reference::records(
               Reference::read_target(simdjson::minify(doc.root))) == expected;
  }
};

}  // namespace hosq_bench::json_cases::long_escaped
