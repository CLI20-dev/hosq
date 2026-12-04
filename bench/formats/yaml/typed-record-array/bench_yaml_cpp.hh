#pragma once

#include <yaml-cpp/yaml.h>

#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::yaml_typed_record_array {

inline auto decode_yaml_cpp(const std::string& input) -> PlainDoc {
  const YAML::Node root = YAML::Load(input);
  const YAML::Node arr = root["records"];
  PlainDoc doc;
  doc.records.reserve(arr.size());
  for (const auto& elem : arr) {
    PlainRecord r;
    r.id = elem["id"].as<std::uint64_t>();
    r.name = elem["name"].as<std::string>();
    r.count = elem["count"].as<std::int64_t>();
    r.ratio = elem["ratio"].as<double>();
    r.active = elem["active"].as<bool>();
    const auto scores = elem["scores"];
    r.scores.reserve(scores.size());
    for (const auto& s : scores) r.scores.push_back(s.as<std::int64_t>());
    doc.records.push_back(std::move(r));
  }
  return doc;
}

inline auto encode_yaml_cpp(const PlainDoc& doc) -> std::string {
  YAML::Emitter out;
  out << YAML::BeginMap << YAML::Key << "records" << YAML::Value
      << YAML::BeginSeq;
  for (const auto& r : doc.records) {
    out << YAML::BeginMap;
    out << YAML::Key << "active" << YAML::Value << r.active;
    out << YAML::Key << "count" << YAML::Value << r.count;
    out << YAML::Key << "id" << YAML::Value << r.id;
    out << YAML::Key << "name" << YAML::Value << r.name;
    out << YAML::Key << "ratio" << YAML::Value << r.ratio;
    out << YAML::Key << "scores" << YAML::Value << YAML::BeginSeq;
    for (auto s : r.scores) out << s;
    out << YAML::EndSeq << YAML::EndMap;
  }
  out << YAML::EndSeq << YAML::EndMap;
  return std::string(out.c_str(), out.size());
}

}  // namespace hosq_bench::yaml_typed_record_array
