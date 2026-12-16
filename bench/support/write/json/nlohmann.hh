#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <utility>

#include "record.hh"

namespace hosq_bench::json_bench {

struct NlohmannWriter {
  using Doc = nlohmann::json;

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

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }

  static void write_target(const PlainDoc& doc, std::string& output) {
    output = make_dom(doc).dump();
  }
};

}  // namespace hosq_bench::json_bench
