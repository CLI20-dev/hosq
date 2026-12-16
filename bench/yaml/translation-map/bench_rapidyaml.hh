#pragma once

#include <ryml.hpp>
#include <ryml_std.hpp>

#include "workloads/run.hh"
#include "workloads/yaml_fixture.hh"

namespace hosq_bench::yaml_cases::translation_map {

using namespace hosq_bench::workloads;

struct NativeYaml : StringBuffer {
  static auto read_target(std::string_view bytes) {
    return ryml::parse_in_arena(ryml::csubstr(bytes.data(), bytes.size()));
  }

  static auto semantic(const ryml::Tree& doc) {
    return nlohmann::json::parse(ryml::emitrs_json<std::string>(doc));
  }

  static void write_target(const ryml::Tree& doc, std::string& out) {
    ryml::emitrs_yaml(doc, &out);
  }
};

}  // namespace hosq_bench::yaml_cases::translation_map
