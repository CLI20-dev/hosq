#pragma once

#include <cstddef>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "workload.hh"

namespace hosq_bench::json_case {

struct Nlohmann {
  using Doc = nlohmann::json;
  // dump() returns its own string, so reserving another buffer would not help.
  static constexpr bool supports_reserve = false;

  static auto prepare(const PlainDoc& plain) -> PlainDoc { return plain; }

  static auto make_dom(const PlainDoc& plain) -> Doc {
    auto rows = Doc::array();
    auto& array = rows.get_ref<Doc::array_t&>();
    array.reserve(plain.records.size());
    for (const auto& source : plain.records) {
      array.emplace_back(Doc{{"id", source.id},
                             {"name", source.name},
                             {"count", source.count},
                             {"ratio", source.ratio},
                             {"active", source.active},
                             {"samples", source.samples},
                             {"scores", source.scores}});
    }
    return Doc{{"records", std::move(rows)}};
  }

  static auto read(std::string_view wire) -> PlainDoc {
    auto parsed = Doc::parse(wire.begin(), wire.end());
    auto& rows = parsed.at("records").get_ref<Doc::array_t&>();
    PlainDoc out;
    out.records.reserve(rows.size());
    for (auto& source : rows) {
      auto& row = out.records.emplace_back();
      row.id = source.at("id").get<std::uint64_t>();
      row.name = std::move(source.at("name").get_ref<std::string&>());
      row.count = source.at("count").get<std::int64_t>();
      row.ratio = source.at("ratio").get<double>();
      row.active = source.at("active").get<bool>();
      row.samples = source.at("samples").get<std::vector<double>>();
      row.scores = source.at("scores").get<std::vector<std::int64_t>>();
    }
    return out;
  }

  static auto make_buffer(std::size_t) -> std::string { return {}; }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }

  static void write(const PlainDoc& doc, std::string& output) {
    output = make_dom(doc).dump();
  }
};

}  // namespace hosq_bench::json_case
