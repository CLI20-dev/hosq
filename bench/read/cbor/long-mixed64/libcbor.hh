#pragma once

#include "verify/libcbor.hh"

namespace hosq_bench::read_cbor::long_mixed64 {

using cbor_bench::CborDocument;

struct NativeReader : cbor_bench::LibcborReader {
  static auto read(std::string_view wire) -> CborDocument {
    cbor_load_result result{};
    CborDocument doc(
        cbor_load(reinterpret_cast<const unsigned char*>(wire.data()),
                  wire.size(), &result),
        &cbor_intermediate_decref);
    if (!doc || result.error.code != CBOR_ERR_NONE || result.read != wire.size())
      std::abort();
    return doc;
  }
};

}  // namespace hosq_bench::read_cbor::long_mixed64
