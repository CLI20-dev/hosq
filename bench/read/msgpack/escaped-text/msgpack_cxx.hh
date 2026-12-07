#pragma once

#include "verify/msgpack_cxx.hh"

namespace hosq_bench::read_msgpack::escaped_text {

struct NativeReader : msgpack_bench::MsgpackCxxReader {
  static auto read(std::string_view wire) -> msgpack::object_handle {
    std::size_t consumed = 0;
    auto doc = msgpack::unpack(wire.data(), wire.size(), consumed);
    if (consumed != wire.size()) std::abort();
    return doc;
  }
};

}  // namespace hosq_bench::read_msgpack::escaped_text
