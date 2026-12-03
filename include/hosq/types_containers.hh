#pragma once

#include "hosq/pipeline/typed_containers.hh"
#include "hosq/pipeline/variant.hh"
#include "hosq/types_field.hh"

namespace hosq::types::value {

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

/// Presence storage, not a nullable conversion: a present value must decode as
/// E (including Null only when E accepts it). Empty optionals represent absence
/// and cannot be encoded as values.
template <hosq::detail::ElemT E>
using Optional = Elem<decode::optional<E> | store::assign,
                      step<encode::detail::TypedOptionalImpl<E>>>;

/// A variant of candidate Elem or aggregate schemas, tried in declaration order
/// and stored as std::variant<...>.
template <class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (hosq::detail::EntryCodecT<Candidates> && ...))
using Variant = Elem<decode::variant<Candidates...> | store::assign,
                     encode::variant<Candidates...>>;

}  // namespace hosq::types::value

namespace hosq::types {

template <StringLiteral K, hosq::detail::ElemT E, auto... Opts>
using Array =
    detail::OnceField<K, decode::array<E>,
                      step<encode::detail::TypedOptionalImpl<value::Array<E>>>,
                      Opts...>;

template <StringLiteral K, hosq::detail::ElemT KeyElem,
          hosq::detail::ElemT ValueElem, auto... Opts>
using Mapping = detail::OnceField<
    K, decode::mapping<KeyElem, ValueElem>,
    step<encode::detail::TypedOptionalImpl<value::Mapping<KeyElem, ValueElem>>>,
    Opts...>;

/// A field that may be absent while decoding. A present value must match E,
/// with no implicit null conversion.
template <StringLiteral K, hosq::detail::ElemT E, auto... Opts>
using Optional = detail::OnceField<K, step<decode::detail::TypedValueImpl<E>>,
                                   step<encode::detail::TypedOptionalImpl<E>>,
                                   allow_missing, Opts...>;

/// A named variant field accepting any of Candidates... in declaration order.
template <StringLiteral K, class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (hosq::detail::EntryCodecT<Candidates> && ...))
using Variant = detail::OnceField<
    K, decode::variant<Candidates...>,
    step<encode::detail::TypedOptionalImpl<value::Variant<Candidates...>>>>;

}  // namespace hosq::types
