#pragma once

#include <concepts>
#include <cstdint>

#include "hosq/element.hh"
#include "hosq/entry.hh"
#include "hosq/field.hh"
#include "hosq/pipeline/detail/scalar_value.hh"
#include "hosq/pipeline/extended_decode.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/typed_containers.hh"
#include "hosq/pipeline/typed_decode.hh"
#include "hosq/pipeline/variant.hh"
#include "hosq/types_string.hh"

namespace hosq::types {

template <std::signed_integral T = std::int64_t>
using Int = detail::ScalarValue<decode::integer<T>>;
template <std::unsigned_integral T = std::uint64_t>
  requires(!std::same_as<T, bool>)
using Uint = detail::ScalarValue<decode::unsigned_integer<T>>;
template <class T = double>
  requires(std::same_as<T, float> || std::same_as<T, double>)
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
using Bytes = detail::ScalarValue<decode::bytes>;

using Instant = detail::ScalarValue<decode::instant>;
using OffsetDateTime = detail::ScalarValue<decode::offset_date_time>;
using LocalDateTime = detail::ScalarValue<decode::local_date_time>;
using LocalDate = detail::ScalarValue<decode::local_date>;
using LocalTime = detail::ScalarValue<decode::local_time>;
using Decimal128 = detail::ScalarValue<decode::decimal128>;
using ObjectId = detail::ScalarValue<decode::object_id>;
using BsonTimestamp = detail::ScalarValue<decode::bson_timestamp>;
using Extension = detail::ScalarValue<decode::msgpack_extension>;

/// A strict array of Elem values, stored as vector<E::storage_type>.
template <hosq::detail::ElemT E>
using Array = Elem<decode::array<E> | store::assign,
                   step<encode::detail::TypedArrayImpl<E>>>;

/// A strict object/map stored as MappingValue key/value pairs. Both directions
/// reject semantically equal duplicate keys; keys and values always remain
/// paired. The concrete codec still controls representable key kinds and root
/// shapes.
template <hosq::detail::ElemT KeyElem, hosq::detail::ElemT ValueElem>
using Mapping = Elem<decode::mapping<KeyElem, ValueElem> | store::assign,
                     step<encode::detail::TypedMappingImpl<KeyElem, ValueElem>>>;

/// A variant of candidate Elem or aggregate schemas, tried in declaration order
/// and stored as std::variant<...>.
template <class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (hosq::detail::EntryCodecT<Candidates> && ...))
using Variant = Elem<decode::variant<Candidates...> | store::assign,
                     encode::variant<Candidates...>>;

}  // namespace hosq::types
