#pragma once

#include <ryml.hpp>
#include <ryml_std.hpp>

#include "hosq/format/yaml/writer.hh"
#include "workloads/wire.hh"

namespace hosq_bench::workloads {

// Use block collections and ordinary mapping keys in the shared YAML input.
template <>
inline auto encode_fixture<hosq::yaml::Writer<>>(const Json& source)
    -> std::string {
  const auto text = source.dump();
  auto tree = ryml::parse_in_arena(ryml::csubstr(text.data(), text.size()));
  for (ryml::id_type i = 0; i < tree.size(); ++i) {
    auto node = tree.ref(i);
    if (node.has_key()) node.set_key_style(ryml::KEY_PLAIN);
    if (node.is_container()) node.set_container_style(ryml::BLOCK);
  }
  return ryml::emitrs_yaml<std::string>(tree);
}

}  // namespace hosq_bench::workloads
