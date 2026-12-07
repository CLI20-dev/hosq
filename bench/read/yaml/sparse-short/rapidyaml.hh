#pragma once

#include "verify/rapidyaml.hh"

namespace hosq_bench::read_yaml::sparse_short {

struct NativeReader : yaml_bench::RapidYamlReader {
  static auto read(std::string_view wire) -> ryml::Tree {
    return ryml::parse_in_arena(ryml::csubstr(wire.data(), wire.size()));
  }
};

}  // namespace hosq_bench::read_yaml::sparse_short
