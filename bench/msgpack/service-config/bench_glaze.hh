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

#include "workloads/run.hh"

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

  static auto read_target(std::string_view wire) -> Doc {
    Doc doc;
    if (auto e = glz::read<options>(doc, wire)) {
      std::cerr << glz::format_error(e, wire) << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write_target(const auto& doc, std::string& out) {
    out.clear();
    if (auto e = glz::write<options>(doc, out)) {
      std::cerr << glz::format_error(e, out) << '\n';
      std::abort();
    }
  }

  static auto semantic(const Doc& doc) {
    std::string bytes;
    if (auto error = glz::write_json(doc, bytes))
      throw std::runtime_error(glz::format_error(error, bytes));
    return nlohmann::json::parse(bytes);
  }
};

using GlazeTyped = Glaze<ServiceConfig>;
using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::msgpack_cases::service_config
