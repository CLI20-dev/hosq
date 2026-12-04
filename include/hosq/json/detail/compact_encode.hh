#pragma once

#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "hosq/pipeline/typed_containers.hh"

namespace hosq::json {
template <std::size_t MaxDepth>
class CompactWriter;

namespace compact_detail {
using ValuePipeline = std::remove_cv_t<decltype(encode::value)>;

template <class T>
concept IdentityInput =
    std::same_as<typename ext::InputView<T>::identity_view, ext::InputView<T>>;

template <class W, class P>
concept DefaultPipeline =
    std::same_as<typename ext::EncodePipeline<W, P>::default_pipeline,
                 ext::EncodePipeline<W, P>>;

template <class W>
concept NativeAdapter =
    DefaultPipeline<W, ValuePipeline> &&
    std::same_as<typename WriterTraits<W>::compact_writer, W> &&
    std::same_as<typename ext::EncodeValue<W>::native_adapter,
                 ext::EncodeValue<W>>;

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

template <class W, class P>
using RecordIntegers = RecordNumbers<W, P, false>;

template <class W, class F, bool AllowReal = NativeAdapter<W>>
concept RecordMember =
    hosq::detail::ConstKeyEntryT<F> &&
    IdentityInput<typename F::value_type::storage_type> &&
    ((std::same_as<typename F::value_type::encoder_type, ValuePipeline> &&
      inline_scalar<typename F::value_type::storage_type>) ||
     RecordNumbers<W, typename F::value_type::encoder_type,
                   AllowReal>::value);

template <class W, class T, bool AllowReal = NativeAdapter<W>>
consteval auto is_record() -> bool {
  if constexpr (std::is_aggregate_v<T> && std::is_standard_layout_v<T> &&
                (hosq::detail::AsEntryTupleT<T> ||
                 hosq::detail::AsTryEntryTupleT<T>)) {
    using Fields = decltype(hosq::detail::as_tuple(std::declval<T&>()));
    return []<class... F>(std::type_identity<std::tuple<F...>>) {
      return (RecordMember<W, record_field_t<F>, AllowReal> && ...);
    }(std::type_identity<Fields>{});
  }
  return false;
}

// Only exact, single-step standard pipelines specialize stored input.
template <class Step>
struct CompactEncodeStep {};

template <>
struct CompactEncodeStep<encode::detail::ValueImpl> {
  template <class T, NativeAdapter W>
    requires(std::same_as<T, std::string> ||
             std::same_as<T, std::optional<std::string>>)
  static auto encode(const T& input, W& writer) -> void {
    (void)hosq::detail::encode_native_value(input, writer);
  }

  template <CompactNumber T, NativeAdapter W>
  static auto encode(const std::vector<T>& values, W& writer) -> void {
    WriterTraits<W>::write_numbers(writer, std::span<const T>(values));
  }

  template <class Row, NativeAdapter W>
    requires(is_record<W, Row>())
  static auto encode(const std::vector<Row>& rows, W& writer) -> void {
    // A member may itself own the output string. Snapshot before punctuation
    // changes that member, just as by-value pipeline invocation would.
    if (WriterTraits<W>::contains_output(writer, std::span<const Row>(rows)))
      (void)hosq::detail::encode_native_value(std::vector<Row>(rows), writer);
    else
      WriterTraits<W>::write_records(writer, std::span<const Row>(rows));
  }
};

template <class E>
  requires std::same_as<typename E::encoder_type, ValuePipeline> &&
           IdentityInput<typename E::storage_type>
struct CompactEncodeStep<encode::detail::TypedArrayImpl<E>> {
  template <class T, NativeAdapter W>
    requires std::same_as<T, std::vector<typename E::storage_type>> &&
             (CompactNumber<typename E::storage_type> ||
              is_record<W, typename E::storage_type>())
  static auto encode(const T& values, W& writer) -> void {
    CompactEncodeStep<encode::detail::ValueImpl>::encode(values, writer);
  }
};

template <class E>
struct CompactEncodeStep<encode::detail::TypedOptionalImpl<E>> {
  template <class T, NativeAdapter W>
    requires std::same_as<T, std::optional<typename E::storage_type>> &&
             DefaultPipeline<W, typename E::encoder_type> &&
             IdentityInput<typename E::storage_type> &&
             requires(const typename E::storage_type& value, W& w) {
               ext::EncodePipeline<W, typename E::encoder_type>::encode(value,
                                                                        w);
             }
  static auto encode(const T& value, W& writer) -> void {
    if (value)
      ext::EncodePipeline<W, typename E::encoder_type>::encode(*value, writer);
    else
      (void)hosq::detail::encode_error(
          writer, ErrorCode::invalid_object_state,
          "empty optional is missing and has no value to encode");
  }
};
}  // namespace compact_detail
}  // namespace hosq::json

namespace hosq::ext {
template <std::size_t Depth, auto Step>
struct EncodePipeline<json::CompactWriter<Depth>, Pipeline<Step>>
    : json::compact_detail::CompactEncodeStep<std::remove_cv_t<decltype(Step)>> {
  using default_pipeline = EncodePipeline;
};
}  // namespace hosq::ext
