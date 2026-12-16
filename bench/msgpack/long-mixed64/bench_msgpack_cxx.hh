#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

// msgpack-cxx 7 expects <type_traits> to be included first.
#include <msgpack.hpp>

#include "consume.hh"
#include "verify/msgpack_cxx_records.hh"

namespace hosq_bench::msgpack_cases::long_mixed64 {

struct NativeMsgpack : msgpack_bench::RecordCheck {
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

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> msgpack::object_handle {
    std::size_t consumed = 0;
    auto doc = msgpack::unpack(wire.data(), wire.size(), consumed);
    if (consumed != wire.size()) std::abort();
    return doc;
  }
};

}  // namespace hosq_bench::msgpack_cases::long_mixed64
