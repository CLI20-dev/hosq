#pragma once

#include <nlohmann/json.hpp>

#include "workloads/run.hh"
#include "yyjson.hh"

namespace hosq_bench::workloads {

struct NativeJson : StringBuffer {
  static auto read(std::string_view bytes) {
    return nlohmann::json::parse(bytes);
  }

  static const auto& semantic(const nlohmann::json& doc) { return doc; }

  static void write(const nlohmann::json& doc, std::string& out) {
    out = doc.dump();
  }
};

struct YyjsonModel : YyjsonCodec {
  static auto semantic(const Document& doc) {
    auto out = make_buffer();
    write(doc, out);
    return nlohmann::json::parse(bytes(out));
  }
};

}  // namespace hosq_bench::workloads
