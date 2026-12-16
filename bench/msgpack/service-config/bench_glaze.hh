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

namespace hosq_bench::msgpack_cases::service_config {

struct Listener {
  std::string host;
  std::uint16_t port;
  bool encrypted;
};

struct Policy {
  std::uint32_t max_attempts;
  std::uint32_t backoff_ms;
};

struct ServiceConfig {
  std::string service;
  Listener listen;
  Policy retry;
  bool enabled;
  std::vector<std::string> origins;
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

using GlazeTyped = Glaze<ServiceConfig>;
using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::msgpack_cases::service_config
