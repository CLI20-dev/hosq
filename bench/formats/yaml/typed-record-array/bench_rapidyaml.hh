#pragma once

#include <ryml.hpp>
#include <ryml_std.hpp>
#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::yaml_typed_record_array {

inline auto decode_ryml(std::string_view input) -> PlainDoc {
  const ryml::Tree tree =
      ryml::parse_in_arena(ryml::csubstr(input.data(), input.size()));
  const ryml::ConstNodeRef root = tree.crootref();
  const ryml::ConstNodeRef arr = root["records"];
  PlainDoc doc;
  doc.records.reserve(arr.num_children());
  for (const ryml::ConstNodeRef elem : arr.children()) {
    PlainRecord r;
    elem["id"] >> r.id;
    elem["name"] >> r.name;
    elem["count"] >> r.count;
    elem["ratio"] >> r.ratio;
    elem["active"] >> r.active;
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

inline auto encode_ryml(const PlainDoc& doc, ryml::Tree& tree, std::string& out)
    -> std::size_t {
  tree.clear();
  tree.clear_arena();
  ryml::NodeRef root = tree.rootref();
  root |= ryml::MAP;
  ryml::NodeRef records = root["records"];
  records |= ryml::SEQ;
  for (const auto& r : doc.records) {
    ryml::NodeRef elem = records.append_child();
    elem |= ryml::MAP;
    elem["active"] << r.active;
    elem["count"] << r.count;
    elem["id"] << r.id;
    elem["name"] << r.name;
    elem["ratio"] << r.ratio;
    ryml::NodeRef scores = elem["scores"];
    scores |= ryml::SEQ;
    for (auto s : r.scores) scores.append_child() << s;
  }
  ryml::emitrs_yaml(tree, &out);
  return out.size();
}

}  // namespace hosq_bench::yaml_typed_record_array
