#pragma once

namespace hosq::detail {

// Binary codecs and SIMD intrinsics consume the object representation of
// contiguous storage, including strings whose element type is char.
[[nodiscard]] inline auto byte_data(const void* data) noexcept -> const
    unsigned char* {
  return static_cast<const unsigned char*>(data);
}

[[nodiscard]] inline auto byte_data(void* data) noexcept -> unsigned char* {
  return static_cast<unsigned char*>(data);
}

[[nodiscard]] inline auto char_data(const void* data) noexcept -> const char* {
  return static_cast<const char*>(data);
}

}  // namespace hosq::detail
