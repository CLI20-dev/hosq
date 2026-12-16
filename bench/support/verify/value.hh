#pragma once

#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <nlohmann/json.hpp>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

#include "consume.hh"
#include "hosq/hosq.hh"

namespace hosq_bench {

using Digest = std::array<unsigned char, 32>;

namespace verify {

using Value = nlohmann::json;

// Sorted object keys, ordered arrays and exact integer values across formats.
// JSON coordinates like 180 and typed coordinates like 180.0 must agree.
inline void normalize(Value& v) {
  if (v.is_structured()) {
    for (auto& child : v) normalize(child);
  } else if (v.is_number_float()) {
    const double d = v.get<double>();
    if (!std::isfinite(d)) throw std::runtime_error("nonfinite benchmark value");
    if (std::trunc(d) == d && d >= -0x1p63 && d < 0x1p64) {
      if (d < 0)
        v = static_cast<std::int64_t>(d);
      else
        v = static_cast<std::uint64_t>(d);
    }
  }
}

inline auto digest(Value v) -> Digest {
  normalize(v);
  const auto data = Value::to_cbor(v);
  Digest result{};
#ifdef __APPLE__
  if (data.size() > UINT32_MAX) throw std::length_error("benchmark value too large");
  CC_SHA256(data.data(), static_cast<CC_LONG>(data.size()), result.data());
#else
  if (!SHA256(data.data(), data.size(), result.data())) throw std::runtime_error("SHA-256 failed");
#endif
  return result;
}

inline auto value(hosq::DomView node) -> Value {
  using K = hosq::DomKind;
  switch (node.kind()) {
    case K::Null:
      return nullptr;
    case K::Bool:
      return node.as<K::Bool>().value();
    case K::Int64:
      return node.as<K::Int64>().value();
    case K::Uint64:
      return node.as<K::Uint64>().value();
    case K::Double:
      return node.as<K::Double>().value();
    case K::String:
      return std::string(node.as<K::String>().value());
    case K::Array: {
      auto a = Value::array();
      node.for_each_element([&](auto item) { a.push_back(value(item)); });
      return a;
    }
    case K::Object: {
      auto obj = Value::object();
      node.for_each_pair([&](hosq::DomView key, auto item) {
        obj[std::string(key.as<K::String>().value())] = value(item);
      });
      return obj;
    }
    default:
      throw std::runtime_error("unsupported benchmark DOM value");
  }
}

// Inspect the decoded model without invoking the writer being benchmarked.
template <class T>
auto value(const T& x) -> Value {
  if constexpr (std::same_as<T, hosq::Dom>)
    return value(x.view());
  else if constexpr (std::same_as<T, glz::generic_u64>) {
    return std::visit([](const auto& item) { return value(item); }, x.data);
  } else if constexpr (requires { *x; })
    return value(*x);
  else if constexpr (std::is_arithmetic_v<T> || std::same_as<T, std::nullptr_t>)
    return x;
  else if constexpr (std::convertible_to<T, std::string_view>)
    return std::string(x);
  else if constexpr (requires { typename T::mapped_type; }) {
    auto obj = Value::object();
    for (const auto& [key, item] : x) obj[std::string(key)] = value(item);
    return obj;
  } else if constexpr (std::ranges::range<T>) {
    auto a = Value::array();
    for (const auto& item : x) a.push_back(value(item));
    return a;
  } else {
    auto obj = Value::object();
    std::size_t i = 0;
    glz::for_each_field(
        x, [&](const auto& field) { obj[std::string(glz::reflect<T>::keys[i++])] = value(field); });
    return obj;
  }
}

}  // namespace verify

struct Input {
  std::string wire;
  Digest expected;
};

template <class Codec>
auto result_digest(const auto& sample) -> Digest {
  if constexpr (requires { Codec::records(sample); })
    return verify::digest(verify::value(Codec::records(sample)));
  else if constexpr (requires { Codec::to_json(sample); })
    return verify::digest(Codec::to_json(sample));
  else
    return verify::digest(verify::value(sample));
}

template <class Codec>
bool verify_read(const Input& input) {
  bool matches = false;
  std::array once{
      [&](const auto& result) { matches = result_digest<Codec>(result) == input.expected; }};
  Codec::read_target(once, input.wire);
  return matches;
}

template <class Codec, class Reference>
auto verify_write(const auto& model, const Input& input) -> std::optional<std::int64_t> {
  std::optional<std::int64_t> size;
  std::array once{[&](std::string_view output) {
    const auto decoded = Reference::read_model(output);
    if (result_digest<Reference>(decoded) == input.expected)
      size = static_cast<std::int64_t>(output.size());
  }};
  Codec::write_target(once, model);
  return size;
}

}  // namespace hosq_bench
