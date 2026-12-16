#pragma once

#include <nlohmann/json.hpp>

#include "workloads/run.hh"

namespace hosq_bench::json_cases::translation_map {

using namespace hosq_bench::workloads;

struct NativeJson : StringBuffer {
  static auto read(std::string_view bytes) {
    return nlohmann::json::parse(bytes);
  }

  static const auto& semantic(const nlohmann::json& doc) { return doc; }

  static void write(const nlohmann::json& doc, std::string& out) {
    out = doc.dump();
  }
};

}  // namespace hosq_bench::json_cases::translation_map
