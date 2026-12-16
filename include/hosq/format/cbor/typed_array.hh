#pragma once

#include <bit>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "hosq/types.hh"

namespace hosq::cbor {
namespace detail {

template <class E>
struct EncodeTypedArray;

}

/*******************************************************************************
 * Public API
 ******************************************************************************/

/// A document-backed numeric span. CBOR writes an RFC 8746 byte string.
/// Other formats use their ordinary array encoding.
template <class E>
  requires(std::same_as<E, types::Int8> || std::same_as<E, types::Int16> ||
           std::same_as<E, types::Int32> || std::same_as<E, types::Int64> ||
           std::same_as<E, types::Uint8> || std::same_as<E, types::Uint16> ||
           std::same_as<E, types::Uint32> || std::same_as<E, types::Uint64> ||
           std::same_as<E, types::Float32> || std::same_as<E, types::Float64>)
using TypedArray = Elem<decode::array<E> | store::assign, step<detail::EncodeTypedArray<E>>>;

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace detail {

constexpr auto array_width(unsigned tag) -> unsigned { return 1u << ((tag & 3u) + (tag >= 80)); }

template <class T>
constexpr auto array_tag() -> unsigned {
  static_assert(std::endian::native == std::endian::little ||
                std::endian::native == std::endian::big);
  constexpr unsigned base = std::floating_point<T> ? 79 : std::is_signed_v<T> ? 72 : 64;
  constexpr unsigned order = sizeof(T) > 1 && std::endian::native == std::endian::little ? 4 : 0;
  return base + order + std::countr_zero(sizeof(T));
}

template <class E>
struct EncodeTypedArray {
  template <class Context>
    requires(!std::is_const_v<Context>)
  void operator()(const auto& value, Context& ctx) const {
    if constexpr (requires { ctx.writer().write_typed_array(value); })
      (void)ctx.writer().write_typed_array(value);
    else
      encode::detail::TypedArrayImpl<E>{}(value, ctx);
  }
};

}  // namespace detail
}  // namespace hosq::cbor
