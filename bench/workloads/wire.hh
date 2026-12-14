#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace hosq_bench::workloads {

using Json = nlohmann::ordered_json;

inline auto shuffled(const Json& node, std::mt19937& rng) -> Json {
  if (node.is_array()) {
    auto out = Json::array();
    for (const auto& item : node) out.push_back(shuffled(item, rng));
    return out;
  }
  if (!node.is_object()) return node;
  std::vector<std::string> keys;
  for (const auto& item : node.items()) keys.push_back(item.key());
  std::shuffle(keys.begin(), keys.end(), rng);
  auto out = Json::object();
  for (const auto& key : keys) out[key] = shuffled(node.at(key), rng);
  return out;
}

template <class Writer>
auto encode_fixture(const Json& source) -> std::string {
  hosq::Document<> dom;
  dom.assign(source.dump());
  if (auto error = hosq::parse<hosq::json::Reader<>>(dom))
    throw std::runtime_error(std::string(error.detail));
  std::string out;
  if (auto error = hosq::dump<Writer>(*dom, out))
    throw std::runtime_error(std::string(error.detail));
  return out;
}

inline auto fixture_path(const std::filesystem::path& root, std::string_view fmt,
                         std::string_view name) -> std::filesystem::path {
  return root / fmt / name / ("input." + std::string(fmt));
}

}  // namespace hosq_bench::workloads
