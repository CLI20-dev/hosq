#pragma once

#include <type_traits>

#include "hosq/detail/type_traits.hh"

namespace hosq::encode::detail {

struct ValueImpl;
template <hosq::detail::ElemT E>
struct TypedArrayImpl;
template <hosq::detail::ElemT K, hosq::detail::ElemT V>
struct TypedMappingImpl;
template <hosq::detail::ElemT E>
struct TypedOptionalImpl;

}  // namespace hosq::encode::detail

namespace hosq::detail {

template <class Step>
struct IsReadOnlySemanticEncodeStep : std::false_type {};

template <>
struct IsReadOnlySemanticEncodeStep<encode::detail::ValueImpl> : std::true_type {
};

template <ElemT E>
struct IsReadOnlySemanticEncodeStep<encode::detail::TypedArrayImpl<E>>
    : std::true_type {};

template <ElemT K, ElemT V>
struct IsReadOnlySemanticEncodeStep<encode::detail::TypedMappingImpl<K, V>>
    : std::true_type {};

template <ElemT E>
struct IsReadOnlySemanticEncodeStep<encode::detail::TypedOptionalImpl<E>>
    : std::true_type {};

}  // namespace hosq::detail
