#pragma once

#include <concepts>
#include <cstdlib>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <iostream>
#include <string>
#include <string_view>

#include "record.hh"

namespace hosq_bench {

template <auto Format, class Doc>
struct GlazeCodec {
  struct Options : glz::opts {
    bool validate_trailing_whitespace = Format == glz::JSON;
  };

  static constexpr auto options = [] {
    Options value{};
    value.format = Format;
    return value;
  }();

  static auto prepare(const PlainDoc& p) -> PlainDoc
    requires std::same_as<Doc, PlainDoc>
  {
    return p;
  }

  static auto read(std::string_view wire) -> Doc {
    Doc doc;
    if (auto e = glz::read<options>(doc, wire)) {
      std::cerr << glz::format_error(e, wire) << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write(const auto& doc, std::string& out) {
    out.clear();
    if (auto e = glz::write<options>(doc, out)) {
      std::cerr << glz::format_error(e, out) << '\n';
      std::abort();
    }
  }
};

}  // namespace hosq_bench
