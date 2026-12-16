#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace hosq_bench::cbor_bench {

// Independent of the HOSQ and Glaze tag tables. Both writers use host order.
inline constexpr unsigned order = std::endian::native == std::endian::little ? 4 : 0;

template <class T>
auto unpack(std::uint64_t tag, const unsigned char* bytes, std::size_t length) -> std::vector<T> {
  constexpr unsigned expected = std::is_same_v<T, double> ? 82 : sizeof(T) == 8 ? 75 : 74;
  if (tag != expected + order || length % sizeof(T))
    throw std::runtime_error("unexpected CBOR numeric array");
  std::vector<T> values(length / sizeof(T));
  if (length) std::memcpy(values.data(), bytes, length);
  return values;
}

inline void expand_arrays(nlohmann::json& value) {
  if (value.is_binary()) {
    const auto& b = value.get_binary();
    if (b.subtype() == 82 + order)
      value = unpack<double>(b.subtype(), b.data(), b.size());
    else
      value = unpack<std::int32_t>(b.subtype(), b.data(), b.size());
  } else if (value.is_structured()) {
    for (auto& child : value) expand_arrays(child);
  }
}

}  // namespace hosq_bench::cbor_bench
