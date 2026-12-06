#pragma once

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
