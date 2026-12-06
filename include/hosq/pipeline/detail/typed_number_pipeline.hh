#pragma once

#include <concepts>
#include <type_traits>

#include "hosq/detail/type_traits.hh"
#include "hosq/fwd.hh"

namespace hosq::decode::detail {

template <class, bool>
struct TypedNumberImpl;

template <hosq::detail::ElemT E>
struct TypedArrayImpl;

}  // namespace hosq::decode::detail

namespace hosq::scan::detail {

struct ScanScalar;

}  // namespace hosq::scan::detail

namespace hosq::store::detail {

struct AssignImpl;
struct OnceImpl;

}  // namespace hosq::store::detail

namespace hosq::detail {

template <class Step>
struct TypedNumberStep : std::false_type {};

template <class T, bool Floating>
struct TypedNumberStep<decode::detail::TypedNumberImpl<T, Floating>>
    : std::true_type {
  using elem_type = T;
  static constexpr bool floating = Floating;
};

template <class Pipe, bool AllowOnce = false>
struct TypedNumScalarPipeInfo : std::false_type {};

template <auto Scan, auto Num, auto Store, bool AllowOnce>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           (std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::AssignImpl> ||
            (AllowOnce && std::same_as<std::remove_cvref_t<decltype(Store)>,
                                       store::detail::OnceImpl>)))
struct TypedNumScalarPipeInfo<Pipeline<Scan, Num, Store>, AllowOnce>
    : TypedNumberStep<std::remove_cvref_t<decltype(Num)>> {};

template <class Step>
struct TypedNumberArrayStep : std::false_type {};

template <ElemT E>
struct TypedNumberArrayStep<decode::detail::TypedArrayImpl<E>>
    : TypedNumScalarPipeInfo<typename E::decoder_type> {};

template <class Pipe>
struct TypedNumArrayPipelineInfo : std::false_type {};

template <auto Arr, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::AssignImpl> ||
           std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::OnceImpl>)
struct TypedNumArrayPipelineInfo<Pipeline<Arr, Store>>
    : TypedNumberArrayStep<std::remove_cvref_t<decltype(Arr)>> {
  static constexpr bool is_once =
      std::same_as<std::remove_cvref_t<decltype(Store)>,
                   store::detail::OnceImpl>;
};

}  // namespace hosq::detail
