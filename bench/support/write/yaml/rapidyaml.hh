#pragma once

#include <c4/format.hpp>
#include <limits>
#include <ryml.hpp>
#include <ryml_std.hpp>
#include <string>
#include <string_view>

#include "record.hh"

namespace hosq_bench::yaml_bench {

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

struct RapidYamlWriter {
  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }

  static auto make_buffer() -> std::string { return {}; }

  static void write_target(const PlainDoc& doc, std::string& output) {
    encode_ryml(doc, output);
  }

  static auto bytes(const std::string& output) -> std::string_view {
    return output;
  }
};

}  // namespace hosq_bench::yaml_bench
