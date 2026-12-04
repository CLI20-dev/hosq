#pragma once

#include <cstddef>
#include <cstdlib>
#include <glaze/json.hpp>
#include <iostream>
#include <string>
#include <string_view>

#include "workload.hh"

namespace hosq_bench::json_case {

struct GlazeReadOptions : glz::opts {
  bool validate_trailing_whitespace = true;
};

struct Glaze {
  using Doc = PlainDoc;
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& plain) -> Doc { return plain; }

  static auto read(std::string_view wire) -> Doc {
    Doc doc;
    const auto error = glz::read<GlazeReadOptions{}>(doc, wire);
    if (error) {
      std::cerr << "Glaze JSON read failed: " << glz::format_error(error, wire)
                << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string output;
    output.reserve(reserve);
    return output;
  }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }

  static void write(const Doc& doc, std::string& output) {
    output.clear();
    if (const auto error = glz::write_json(doc, output); error) {
      std::cerr << "Glaze JSON write failed: " << glz::format_error(error)
                << '\n';
      std::abort();
    }
  }
};

}  // namespace hosq_bench::json_case
