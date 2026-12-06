#pragma once

#include <concepts>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

#include "hosq/detail/encode_fwd.hh"
#include "hosq/detail/input_view.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/pipeline/encode.hh"

namespace hosq::detail::record_encode {

using ValuePipeline = std::remove_cv_t<decltype(encode::value)>;

template <class T>
concept IdentityInput =
    std::same_as<typename ext::InputView<T>::identity_view, ext::InputView<T>>;

template <class W, class P>
concept DefaultPipeline =
    std::same_as<typename ext::EncodePipeline<W, P>::default_pipeline,
                 ext::EncodePipeline<W, P>>;

template <class T>
concept CompactNumber =
    (std::integral<T> && !std::same_as<T, bool> && sizeof(T) <= 8) ||
    std::same_as<T, float> || std::same_as<T, double>;

template <class T>
constexpr bool inline_scalar =
    std::is_arithmetic_v<T> || std::same_as<T, std::string>;
template <class T>
constexpr bool inline_scalar<std::optional<T>> = inline_scalar<T>;

template <class T>
struct RecordField {
  using type = T;
};

template <hosq::detail::TryT T>
struct RecordField<T> {
  using type = hosq::detail::try_base_t<T>;
};
template <class T>
using record_field_t = typename RecordField<std::remove_cvref_t<T>>::type;

// Only standard numeric element encoding can bypass the per-element
// writer protocol. Never match an overridden pipeline or input view.
template <class W, class P, bool AllowReal = false>
struct RecordNumbers : std::false_type {};

template <class W, class Step, bool AllowReal>
struct RecordNumberStep : std::false_type {};

template <class W, class E, bool AllowReal>
  requires CompactNumber<typename E::storage_type> &&
           (AllowReal || std::integral<typename E::storage_type>) &&
           std::same_as<typename E::encoder_type, ValuePipeline> &&
           IdentityInput<typename E::storage_type>
struct RecordNumberStep<W, encode::detail::TypedArrayImpl<E>, AllowReal>
    : std::true_type {};

template <class W, class E, bool AllowReal>
  requires IdentityInput<typename E::storage_type>
struct RecordNumberStep<W, encode::detail::TypedOptionalImpl<E>, AllowReal>
    : RecordNumbers<W, typename E::encoder_type, AllowReal> {};

template <class W, auto Step, bool AllowReal>
  requires DefaultPipeline<W, Pipeline<Step>>
struct RecordNumbers<W, Pipeline<Step>, AllowReal>
    : RecordNumberStep<W, std::remove_cv_t<decltype(Step)>, AllowReal> {};

template <class W, class F, bool AllowReal>
concept RecordMember =
    hosq::detail::ConstKeyEntryT<F> &&
    IdentityInput<typename F::value_type::storage_type> &&
    ((std::same_as<typename F::value_type::encoder_type, ValuePipeline> &&
      inline_scalar<typename F::value_type::storage_type>) ||
     RecordNumbers<W, typename F::value_type::encoder_type, AllowReal>::value);

template <class W, class T, bool AllowReal>
consteval auto is_record() -> bool {
  if constexpr (std::is_aggregate_v<T> && std::is_standard_layout_v<T> &&
                (hosq::detail::AsEntryTupleT<T> ||
                 hosq::detail::AsNamedEntryTupleT<T> ||
                 hosq::detail::AsTryEntryTupleT<T>)) {
    using Fields = decltype(hosq::detail::as_tuple(std::declval<T&>()));
    return []<class... F>(std::type_identity<std::tuple<F...>>) -> auto {
      return (RecordMember<W, record_field_t<F>, AllowReal> && ...);
    }(std::type_identity<Fields>{});
  }
  return false;
}

}  // namespace hosq::detail::record_encode
