#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_nlohmann(std::string_view wire) -> PlainDoc {
  auto j = nlohmann::json::from_cbor(wire.begin(), wire.end());
  PlainDoc doc;
  const auto& recs = j.at("records");
  doc.records.reserve(recs.size());
  for (const auto& elem : recs) {
    PlainRecord r;
    r.id = elem.at("id").get<std::uint64_t>();
    r.name = elem.at("name").get<std::string>();
    r.count = elem.at("count").get<std::int64_t>();
    r.ratio = elem.at("ratio").get<double>();
    r.active = elem.at("active").get<bool>();
    r.scores = elem.at("scores").get<std::vector<std::int64_t>>();
    doc.records.push_back(std::move(r));
  }
  return doc;
}

inline auto encode_nlohmann(const PlainDoc& doc, std::vector<std::uint8_t>& out)
    -> std::size_t {
  out.clear();
  nlohmann::json recs = nlohmann::json::array();
  for (const auto& r : doc.records) {
    recs.push_back({
        {"id", r.id},
        {"name", r.name},
        {"count", r.count},
        {"ratio", r.ratio},
        {"active", r.active},
        {"scores", r.scores},
    });
  }
  nlohmann::json root = {{"records", std::move(recs)}};
  nlohmann::json::to_cbor(root, out);
  return out.size();
}

}  // namespace hosq_bench::typed_record_array
