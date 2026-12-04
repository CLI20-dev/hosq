#pragma once

#include <glaze/json.hpp>

#include <cstdlib>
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

  static auto read(std::string_view wire) -> Doc {
    Doc doc;
    const auto error = glz::read<GlazeReadOptions{}>(doc, wire);
    if (error) {
      std::cerr << "Glaze JSON read failed: "
                << glz::format_error(error, wire) << '\n';
      std::abort();
    }
    return doc;
  }

  static void write(const Doc& doc, std::string& output) {
    if (const auto error = glz::write_json(doc, output); error) {
      std::cerr << "Glaze JSON write failed: " << glz::format_error(error)
                << '\n';
      std::abort();
    }
  }
};

}  // namespace hosq_bench::json_case
