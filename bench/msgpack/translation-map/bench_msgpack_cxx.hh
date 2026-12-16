#pragma once

#include <type_traits>  // msgpack-cxx 7 uses std::remove_volatile in its public headers.

#include "verify/msgpack_cxx.hh"
#include "workloads/run.hh"

namespace hosq_bench::msgpack_cases::translation_map {

using namespace hosq_bench::workloads;

struct NativeMsgpack : msgpack_bench::MsgpackCxxReader {
  static auto make_buffer() -> msgpack::sbuffer { return msgpack::sbuffer(0); }

  static auto bytes(const msgpack::sbuffer& out) -> std::string_view {
    return {out.data(), out.size()};
  }

  static void write_target(const msgpack::object_handle& doc,
                           msgpack::sbuffer& out) {
    msgpack::pack(out, doc.get());
  }

  static auto semantic(const msgpack::object_handle& doc) {
    auto out = make_buffer();
    write_target(doc, out);
    return nlohmann::json::from_msgpack(bytes(out));
  }
};

}  // namespace hosq_bench::msgpack_cases::translation_map
