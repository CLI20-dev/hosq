#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>
#include <utility>

#include "record.hh"

namespace hosq_bench::toml_bench {

struct TomlPlusPlusReader {
  static auto read_target(std::string_view wire) -> toml::table {
    return toml::parse(wire);
  }

  static auto records(const toml::table& tbl) -> PlainDoc {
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
};

}  // namespace hosq_bench::toml_bench
