#pragma once

#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <glaze/msgpack.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "consume.hh"

namespace hosq_bench::msgpack_cases::escaped_text {

struct GlazeRecord {
  bool active = false;
  std::int64_t count = 0;
  std::uint64_t id = 0;
  std::string name;
  double ratio = 0.0;
  std::vector<double> samples;
  std::vector<std::int64_t> scores;
};

struct GlazeDoc {
  std::vector<GlazeRecord> records;
};

template <class Doc>
struct Glaze {
  struct Options : glz::opts {
    bool validate_trailing_whitespace = false;
  };

  static constexpr auto options = [] {
    Options value{};
    value.format = glz::MSGPACK;
    return value;
  }();

  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      Doc doc;
      if (auto e = glz::read<options>(doc, wire)) {
        std::cerr << glz::format_error(e, wire) << '\n';
        std::abort();
      }
      consume(state, doc);
    }
  }

  static void write_target(auto& state, const auto& doc) {
    for (auto _ : state) {
      std::string out;
      if (auto e = glz::write<options>(doc, out)) {
        std::cerr << glz::format_error(e, out) << '\n';
        std::abort();
      }
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> Doc {
    Doc doc;
    if (auto e = glz::read<options>(doc, wire)) {
      std::cerr << glz::format_error(e, wire) << '\n';
      std::abort();
    }
    return doc;
  }
};

using GlazeTyped = Glaze<GlazeDoc>;
using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::msgpack_cases::escaped_text
