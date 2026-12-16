#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "record.hh"

namespace hosq_bench::json_bench {

struct NlohmannReader {
  static auto read_target(std::string_view wire) -> nlohmann::json {
    return nlohmann::json::parse(wire.begin(), wire.end());
  }

  static auto records(const nlohmann::json& doc) -> PlainDoc {
    const auto& rows =
        doc.at("records").get_ref<const nlohmann::json::array_t&>();
    PlainDoc out;
    out.records.reserve(rows.size());
    for (const auto& source : rows) {
      auto& row = out.records.emplace_back();
      row.id = source.at("id").get<std::uint64_t>();
      row.name = source.at("name").get<std::string>();
      row.count = source.at("count").get<std::int64_t>();
      row.ratio = source.at("ratio").get<double>();
      row.active = source.at("active").get<bool>();
      row.samples = source.at("samples").get<std::vector<double>>();
      row.scores = source.at("scores").get<std::vector<std::int64_t>>();
    }
    return out;
  }
};

}  // namespace hosq_bench::json_bench
