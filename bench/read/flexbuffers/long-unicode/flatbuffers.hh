#pragma once

#include "verify/flatbuffers.hh"

namespace hosq_bench::read_flexbuffers::long_unicode {

struct NativeReader : flexbuffers_bench::FlatBuffersReader {
  static auto read(std::string_view wire) -> flexbuffers::Reference {
    const auto* data = reinterpret_cast<const std::uint8_t*>(wire.data());
    if (!flexbuffers::VerifyBuffer(data, wire.size())) {
      std::cerr << "FlatBuffers FlexBuffers verification failed\n";
      std::abort();
    }
    return flexbuffers::GetRoot(data, wire.size());
  }
};

}  // namespace hosq_bench::read_flexbuffers::long_unicode
