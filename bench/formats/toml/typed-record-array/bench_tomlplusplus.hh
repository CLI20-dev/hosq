#pragma once

#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>
#include <utility>

#include "workload.hh"

namespace hosq_bench::toml_typed_record_array {

inline auto decode_tomlpp(std::string_view input) -> PlainDoc {
  const auto tbl = toml::parse(input);
  PlainDoc doc;
  const auto* arr = tbl["records"].as_array();
  doc.records.reserve(arr->size());
  for (const auto& elem : *arr) {
    const auto* obj = elem.as_table();
    PlainRecord r;
    r.id = static_cast<std::uint64_t>((*obj)["id"].value_or<std::int64_t>(0));
    r.name = (*obj)["name"].value_or<std::string>("");
    r.count = (*obj)["count"].value_or<std::int64_t>(0);
    r.ratio = (*obj)["ratio"].value_or<double>(0.0);
    r.active = (*obj)["active"].value_or<bool>(false);
    const auto* samples = (*obj)["samples"].as_array();
    r.samples.reserve(samples->size());
    for (const auto& sample : *samples)
      r.samples.push_back(sample.value<double>().value());
    if (const auto* scores = (*obj)["scores"].as_array()) {
      r.scores.reserve(scores->size());
      for (const auto& s : *scores)
        r.scores.push_back(s.value_or<std::int64_t>(0));
    }
    doc.records.push_back(std::move(r));
  }
  return doc;
}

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

struct TomlPlusPlus {
  // The formatter writes to an ostream, not a caller-owned reserved string.
  static constexpr bool supports_reserve = false;

  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }
  static auto read(std::string_view input) -> PlainDoc {
    return decode_tomlpp(input);
  }
  static auto make_buffer(std::size_t /*reserve*/) -> std::string { return {}; }
  static void write(const PlainDoc& doc, std::string& output) {
    output = encode_tomlpp(doc);
  }
  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::toml_typed_record_array
