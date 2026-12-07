#pragma once

#include "verify/tomlplusplus.hh"

namespace hosq_bench::read_toml::sparse_short {

struct NativeReader : toml_bench::TomlPlusPlusReader {
  static auto read(std::string_view wire) -> toml::table {
    return toml::parse(wire);
  }
};

}  // namespace hosq_bench::read_toml::sparse_short
