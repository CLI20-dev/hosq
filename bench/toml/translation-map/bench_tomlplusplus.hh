#pragma once

#include <sstream>
#include <toml++/toml.hpp>

#include "workloads/run.hh"

namespace hosq_bench::toml_cases::translation_map {

using namespace hosq_bench::workloads;

struct NativeToml : StringBuffer {
  static auto read_target(std::string_view bytes) { return toml::parse(bytes); }

  static auto semantic(const toml::table& doc) {
    std::ostringstream stream;
    stream << toml::json_formatter{doc};
    return nlohmann::json::parse(stream.str());
  }

  static void write_target(const toml::table& doc, std::string& out) {
    std::ostringstream stream;
    stream << doc;
    out = std::move(stream).str();
  }
};

}  // namespace hosq_bench::toml_cases::translation_map
