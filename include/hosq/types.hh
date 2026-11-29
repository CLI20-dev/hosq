#pragma once

#include <cstdint>

#include "hosq/element.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/typed_decode.hh"
#include "hosq/pipeline/validate.hh"
#include "hosq/pipeline_util.hh"
#include "hosq/types_field.hh"

namespace hosq::types::detail {

inline constexpr auto string_decoder =
    decode::string_source | construct<std::string> | decode::json_unescape |
    decode::toml_unescape | validate::utf8;

}  // namespace hosq::types::detail

namespace hosq::types::value {
template <std::signed_integral T = std::int64_t>
using Int = detail::ScalarValue<decode::integer<T>>;
template <std::unsigned_integral T = std::uint64_t>
  requires(!std::same_as<T, bool>)
using Uint = detail::ScalarValue<decode::unsigned_integer<T>>;
template <std::floating_point T = double>
using Float = detail::ScalarValue<decode::floating<T>>;
using Int8 = Int<std::int8_t>;
using Int16 = Int<std::int16_t>;
using Int32 = Int<std::int32_t>;
using Int64 = Int<std::int64_t>;
using Uint8 = Uint<std::uint8_t>;
using Uint16 = Uint<std::uint16_t>;
using Uint32 = Uint<std::uint32_t>;
using Uint64 = Uint<std::uint64_t>;
using Float32 = Float<float>;
using Float64 = Float<double>;
using Bool = detail::ScalarValue<decode::typed_boolean>;
using Null = detail::ScalarValue<decode::null>;
using String = detail::ScalarValue<detail::string_decoder>;
using Bytes = detail::ScalarValue<decode::bytes>;
}  // namespace hosq::types::value

namespace hosq::types {
template <StringLiteral K, std::signed_integral T = std::int64_t>
using Int = detail::ScalarField<K, decode::integer<T>>;
template <StringLiteral K, std::unsigned_integral T = std::uint64_t>
  requires(!std::same_as<T, bool>)
using Uint = detail::ScalarField<K, decode::unsigned_integer<T>>;
template <StringLiteral K, std::floating_point T = double>
using Float = detail::ScalarField<K, decode::floating<T>>;
template <StringLiteral K>
using Int8 = Int<K, std::int8_t>;
template <StringLiteral K>
using Int16 = Int<K, std::int16_t>;
template <StringLiteral K>
using Int32 = Int<K, std::int32_t>;
template <StringLiteral K>
using Int64 = Int<K>;
template <StringLiteral K>
using Uint8 = Uint<K, std::uint8_t>;
template <StringLiteral K>
using Uint16 = Uint<K, std::uint16_t>;
template <StringLiteral K>
using Uint32 = Uint<K, std::uint32_t>;
template <StringLiteral K>
using Uint64 = Uint<K>;
template <StringLiteral K>
using Float32 = Float<K, float>;
template <StringLiteral K>
using Float64 = Float<K>;
template <StringLiteral K>
using Bool = detail::ScalarField<K, decode::typed_boolean>;
template <StringLiteral K>
using Null = detail::ScalarField<K, decode::null>;
template <StringLiteral K>
using String = detail::ScalarField<K, detail::string_decoder>;
template <StringLiteral K>
using Bytes = detail::ScalarField<K, decode::bytes>;
}  // namespace hosq::types

#include "hosq/types_containers.hh"
#include "hosq/types_extended.hh"
