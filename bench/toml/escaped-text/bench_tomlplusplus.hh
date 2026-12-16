#pragma once

#include <sstream>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>
#include <utility>

#include "consume.hh"
#include "verify/tomlplusplus_records.hh"

namespace hosq_bench::toml_cases::escaped_text {

struct NativeToml : toml_bench::RecordCheck {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = toml::parse(wire);
      consume(state, result);
    }
  }

  struct OutputModel {
    toml::table doc;
    toml::format_flags flags;
  };

  static auto read_for_output(std::string_view wire) -> OutputModel {
    auto doc = read_model(wire);
    // toml++ may trim the first newline of a multiline string.
    auto flags = toml::toml_formatter::default_flags;
    for (const auto& row : *doc["records"].as_array()) {
      const auto name = (*row.as_table())["name"].value<std::string_view>().value();
      if (name.starts_with('\n') || name.starts_with("\r\n")) {
        flags &= ~toml::format_flags::allow_multi_line_strings;
        break;
      }
    }
    return {std::move(doc), flags};
  }

  static void write_target(auto& state, const OutputModel& model) {
    for (auto _ : state) {
      std::string out;
      std::ostringstream stream;
      stream << toml::toml_formatter{model.doc, model.flags};
      out = std::move(stream).str();
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view bytes) -> toml::table { return toml::parse(bytes); }
};

}  // namespace hosq_bench::toml_cases::escaped_text
