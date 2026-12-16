#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

// msgpack-cxx 7 expects <type_traits> to be included first.
#include <msgpack.hpp>

#include "consume.hh"

namespace hosq_bench::msgpack_cases::translation_map {

struct NativeMsgpack {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      std::size_t consumed = 0;
      auto doc = msgpack::unpack(wire.data(), wire.size(), consumed);
      if (consumed != wire.size()) std::abort();
      consume(state, doc);
    }
  }

  struct Buffer {
    msgpack::sbuffer storage{0};

    operator std::string_view() const { return {storage.data(), storage.size()}; }
  };

  static void write_target(auto& state, const msgpack::object_handle& doc) {
    for (auto _ : state) {
      Buffer out{};
      msgpack::pack(out.storage, doc.get());
      consume(state, std::string_view(out));
    }
  }

  static auto to_json(const msgpack::object_handle& doc) {
    nlohmann::json result;
    std::array once{[&](std::string_view output) { result = nlohmann::json::from_msgpack(output); }};
    write_target(once, doc);
    return result;
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> msgpack::object_handle {
    std::size_t consumed = 0;
    auto doc = msgpack::unpack(wire.data(), wire.size(), consumed);
    if (consumed != wire.size()) std::abort();
    return doc;
  }
};

}  // namespace hosq_bench::msgpack_cases::translation_map
