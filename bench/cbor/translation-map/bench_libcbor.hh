#pragma once

#include "verify/libcbor.hh"
#include "workloads/run.hh"
#include "write/cbor/libcbor.hh"

namespace hosq_bench::cbor_cases::translation_map {

using namespace hosq_bench::workloads;

struct NativeCbor : cbor_bench::LibcborReader {
  using Writer = cbor_bench::LibcborWriter;

  static auto make_buffer() { return Writer::make_buffer(); }

  static auto bytes(const cbor_bench::LibcborBuffer& buf) {
    return Writer::bytes(buf);
  }

  static void write_target(const cbor_bench::CborDocument& doc,
                           cbor_bench::LibcborBuffer& buf) {
    unsigned char* raw = nullptr;
    std::size_t allocated = 0;
    buf.size = cbor_serialize_alloc(doc.get(), &raw, &allocated);
    if (!buf.size) throw std::runtime_error("libcbor serialization failed");
    buf.data.reset(raw);
  }

  static auto semantic(const cbor_bench::CborDocument& doc) {
    auto out = make_buffer();
    write_target(doc, out);
    return nlohmann::json::from_cbor(bytes(out));
  }
};

}  // namespace hosq_bench::cbor_cases::translation_map
