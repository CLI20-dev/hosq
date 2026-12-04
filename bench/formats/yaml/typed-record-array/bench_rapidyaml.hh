#pragma once

#include <c4/format.hpp>
#include <cstddef>
#include <limits>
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

inline auto full_precision(double v) {
  return c4::fmt::real(v, std::numeric_limits<double>::max_digits10,
                       c4::FTOA_FLEX);
}

inline void encode_ryml(const PlainDoc& doc, std::string& out) {
  ryml::Tree tree;
  ryml::NodeRef root = tree.rootref();
  root |= ryml::MAP;
  ryml::NodeRef records = root["records"];
  records |= ryml::SEQ;
  for (const auto& r : doc.records) {
    ryml::NodeRef elem = records.append_child();
    elem |= ryml::MAP;
    elem["active"] << c4::fmt::boolalpha(r.active);
    elem["count"] << r.count;
    elem["id"] << r.id;
    auto name = elem["name"];
    name.set_val(ryml::csubstr(r.name.data(), r.name.size()));
    name.set_val_style(ryml::VAL_DQUO);
    elem["ratio"] << full_precision(r.ratio);
    ryml::NodeRef samples = elem["samples"];
    samples |= ryml::SEQ;
    for (const auto sample : r.samples)
      samples.append_child() << full_precision(sample);
    ryml::NodeRef scores = elem["scores"];
    scores |= ryml::SEQ;
    for (auto s : r.scores) scores.append_child() << s;
  }
  ryml::emitrs_yaml(tree, &out);
}

struct RapidYaml {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }
  static auto read(std::string_view input) -> PlainDoc {
    return decode_ryml(input);
  }
  static auto make_buffer(std::size_t reserve) -> std::string {
    std::string output;
    output.reserve(reserve);
    return output;
  }
  static void write(const PlainDoc& doc, std::string& output) {
    encode_ryml(doc, output);
  }
  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::yaml_typed_record_array
