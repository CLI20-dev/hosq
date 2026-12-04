#pragma once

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
    toml::array scores;
    for (auto s : r.scores) scores.push_back(s);
    obj.insert("scores", std::move(scores));
    records.push_back(std::move(obj));
  }
  root.insert("records", std::move(records));
  std::ostringstream oss;
  oss << root;
  return oss.str();
}

}  // namespace hosq_bench::toml_typed_record_array
