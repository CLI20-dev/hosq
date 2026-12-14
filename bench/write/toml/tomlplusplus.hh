#pragma once

#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>
#include <utility>

#include "record.hh"

namespace hosq_bench::toml_bench {

inline auto encode_tomlpp(const PlainDoc& doc) -> std::string {
  toml::table root;
  toml::array records;
  for (const auto& r : doc.records) {
    toml::table obj;
    obj.insert("active", r.active);
    obj.insert("count", r.count);
    obj.insert("id", static_cast<std::int64_t>(r.id));
    obj.insert("name", r.name);
    obj.insert("ratio", r.ratio);
    toml::array samples;
    for (const auto sample : r.samples) samples.push_back(sample);
    obj.insert("samples", std::move(samples));
    toml::array scores;
    for (auto s : r.scores) scores.push_back(s);
    obj.insert("scores", std::move(scores));
    records.push_back(std::move(obj));
  }
  root.insert("records", std::move(records));
  std::ostringstream oss;
  oss << root;
  return std::move(oss).str();
}

struct TomlPlusPlusWriter {
  // The formatter writes to an ostream, not a caller-owned reserved string.
  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }

  static auto make_buffer() -> std::string { return {}; }

  static void write(const PlainDoc& doc, std::string& output) {
    output = encode_tomlpp(doc);
  }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::toml_bench
