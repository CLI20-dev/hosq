#pragma once

#include <cstdint>
#include <ryml.hpp>
#include <ryml_std.hpp>
#include <string_view>
#include <utility>

#include "record.hh"

namespace hosq_bench::yaml_bench {

struct RapidYamlReader {
  static auto read_target(std::string_view wire) -> ryml::Tree {
    return ryml::parse_in_arena(ryml::csubstr(wire.data(), wire.size()));
  }

  static auto records(const ryml::Tree& tree) -> PlainDoc {
    const auto arr = tree.crootref()["records"];
    PlainDoc doc;
    doc.records.reserve(arr.num_children());
    for (const ryml::ConstNodeRef elem : arr.children()) {
      PlainRecord r;
      elem["id"] >> r.id;
      elem["name"] >> r.name;
      elem["count"] >> r.count;
      elem["ratio"] >> r.ratio;
      elem["active"] >> r.active;
      const ryml::ConstNodeRef samples = elem["samples"];
      r.samples.reserve(samples.num_children());
      for (const ryml::ConstNodeRef s : samples.children()) {
        double v = 0.0;
        s >> v;
        r.samples.push_back(v);
      }
      const ryml::ConstNodeRef scores = elem["scores"];
      r.scores.reserve(scores.num_children());
      for (const ryml::ConstNodeRef s : scores.children()) {
        std::int64_t v = 0;
        s >> v;
        r.scores.push_back(v);
      }
      doc.records.push_back(std::move(r));
    }
    return doc;
  }
};

}  // namespace hosq_bench::yaml_bench
