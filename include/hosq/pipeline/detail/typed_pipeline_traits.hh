#pragma once

#include <concepts>
#include <string>
#include <type_traits>
#include <utility>

#include "hosq/detail/input_view.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/fwd.hh"
#include "hosq/reader_base.hh"

namespace hosq::types::detail {

struct DocumentText;

}

namespace hosq::decode::detail {

struct StringSourceImpl;

template <class>
struct ScalarCodecImpl;

template <class>
struct ExtendedValueImpl;

template <Format>
struct UnescapeStringImpl;

template <class, bool>
struct TypedNumberImpl;

template <hosq::detail::ElemT E>
struct TypedArrayImpl;
template <hosq::detail::ElemT E>
struct SpanImpl;
template <hosq::detail::ElemT K, hosq::detail::ElemT V>
struct TypedMappingImpl;

}  // namespace hosq::decode::detail

namespace hosq::scan::detail {

struct ScanScalar;

}  // namespace hosq::scan::detail

namespace hosq::store::detail {

struct AssignImpl;
struct OnceImpl;
struct OptionalOnceImpl;

}  // namespace hosq::store::detail

namespace hosq::validate::detail {

struct ReaderUtf8Impl;

}  // namespace hosq::validate::detail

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

template <class Step>
concept TypedStore = std::same_as<Step, store::detail::AssignImpl> ||
                     std::same_as<Step, store::detail::OnceImpl> ||
                     std::same_as<Step, store::detail::OptionalOnceImpl>;

// Recognize only the complete built-in pipelines. A custom transform must
// always run, even when its result type is also a view.
template <class Pipe>
inline constexpr bool document_text = false;

template <auto Scan, auto Source, auto Text, auto Utf8, auto Store>
inline constexpr bool document_text<Pipeline<Scan, Source, Text, Utf8, Store>> =
    std::same_as<std::remove_cv_t<decltype(Scan)>, scan::detail::ScanScalar> &&
    std::same_as<std::remove_cv_t<decltype(Source)>,
                 decode::detail::StringSourceImpl> &&
    std::same_as<std::remove_cv_t<decltype(Text)>,
                 types::detail::DocumentText> &&
    std::same_as<std::remove_cv_t<decltype(Utf8)>,
                 validate::detail::ReaderUtf8Impl> &&
    (std::same_as<std::remove_cv_t<decltype(Store)>, store::detail::OnceImpl> ||
     std::same_as<std::remove_cv_t<decltype(Store)>, store::detail::AssignImpl>);

template <class Step>
struct SpanElement : std::false_type {};

template <ElemT E>
struct SpanElement<decode::detail::SpanImpl<E>>
    : TypedNumScalarPipeInfo<typename E::decoder_type> {
  static constexpr bool text = document_text<typename E::decoder_type>;
};

template <class Pipe>
struct DocumentArray : std::false_type {
  static constexpr bool text = false;
};

template <auto Array, auto Store>
  requires(std::same_as<std::remove_cv_t<decltype(Store)>,
                        store::detail::OnceImpl> ||
           std::same_as<std::remove_cv_t<decltype(Store)>,
                        store::detail::AssignImpl>) &&
          is_specialization_v<std::remove_cv_t<decltype(Array)>,
                              decode::detail::SpanImpl>
struct DocumentArray<Pipeline<Array, Store>>
    : SpanElement<std::remove_cv_t<decltype(Array)>> {};

template <class Pipe, bool AllowWithoutYaml = false, bool AllowOptional = false>
struct IsOwnedTypedStringPipeline : std::false_type {};

template <auto Scan, auto Src, auto Make, auto JsonUnesc, auto TomlUnesc,
          auto Utf8, auto Store, bool AllowOptional>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           std::same_as<std::remove_cvref_t<decltype(Src)>,
                        decode::detail::StringSourceImpl> &&
           std::same_as<std::remove_cvref_t<decltype(Make)>,
                        ConstructFn<std::string>> &&
           std::same_as<std::remove_cvref_t<decltype(JsonUnesc)>,
                        decode::detail::UnescapeStringImpl<Format::json>> &&
           std::same_as<std::remove_cvref_t<decltype(TomlUnesc)>,
                        decode::detail::UnescapeStringImpl<Format::toml>> &&
           std::same_as<std::remove_cvref_t<decltype(Utf8)>,
                        validate::detail::ReaderUtf8Impl> &&
           (std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::OnceImpl> ||
            std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::AssignImpl> ||
            (AllowOptional && std::same_as<std::remove_cv_t<decltype(Store)>,
                                           store::detail::OptionalOnceImpl>)))
struct IsOwnedTypedStringPipeline<
    Pipeline<Scan, Src, Make, JsonUnesc, TomlUnesc, Utf8, Store>, true,
    AllowOptional> : std::true_type {
  static constexpr bool is_once =
      std::same_as<std::remove_cvref_t<decltype(Store)>,
                   store::detail::OnceImpl>;
};

template <auto Scan, auto Src, auto Make, auto Json, auto Toml, auto Yaml,
          auto Utf8, auto Store, bool AllowWithoutYaml, bool AllowOptional>
  requires std::same_as<std::remove_cvref_t<decltype(Yaml)>,
                        decode::detail::UnescapeStringImpl<Format::yaml>>
struct IsOwnedTypedStringPipeline<
    Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>, AllowWithoutYaml,
    AllowOptional>
    : IsOwnedTypedStringPipeline<
          Pipeline<Scan, Src, Make, Json, Toml, Utf8, Store>, true,
          AllowOptional> {};

// The scalar codec and the composed string pipeline have the same checked
// native read for binary formats. Text readers retain their own escape rules.
template <class Pipe>
struct BinaryOwnedStringPipeline : IsOwnedTypedStringPipeline<Pipe> {};

template <auto Scan, auto Codec, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           std::same_as<std::remove_cvref_t<decltype(Codec)>,
                        decode::detail::ScalarCodecImpl<std::string>> &&
           std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::OnceImpl>)
struct BinaryOwnedStringPipeline<Pipeline<Scan, Codec, Store>> : std::true_type {
  static constexpr bool is_once = true;
};

template <class Step>
struct OwnedStringMappingStep : std::false_type {};

template <ElemT K, ElemT V>
struct OwnedStringMappingStep<decode::detail::TypedMappingImpl<K, V>>
    : std::bool_constant<
          BinaryOwnedStringPipeline<typename K::decoder_type>::value &&
          BinaryOwnedStringPipeline<typename V::decoder_type>::value> {};
template <class Pipe>
inline constexpr bool binary_string_mapping = false;
template <auto Step, auto Store>
inline constexpr bool binary_string_mapping<Pipeline<Step, Store>> =
    std::same_as<std::remove_cv_t<decltype(Store)>, store::detail::OnceImpl> &&
    OwnedStringMappingStep<std::remove_cv_t<decltype(Step)>>::value;

// Select the direct container header only for vectors of records.
// The element decoder still runs the original pipeline for every item.
template <class Step>
struct RecordArrayStep : std::false_type {};

template <ElemT E>
struct RecordArrayStep<decode::detail::TypedArrayImpl<E>>
    : std::bool_constant<std::is_class_v<typename E::storage_type> &&
                         std::is_aggregate_v<typename E::storage_type>> {};

template <ElemT E>
struct RecordArrayStep<decode::detail::SpanImpl<E>>
    : RecordArrayStep<decode::detail::TypedArrayImpl<E>> {};

template <class Pipe>
inline constexpr bool record_array = false;

template <auto Array, auto Store>
inline constexpr bool record_array<Pipeline<Array, Store>> =
    RecordArrayStep<std::remove_cv_t<decltype(Array)>>::value;

template <class Step>
struct BinaryStringArrayStep : std::false_type {};

template <ElemT E>
struct BinaryStringArrayStep<decode::detail::TypedArrayImpl<E>>
    : BinaryOwnedStringPipeline<typename E::decoder_type> {};

template <class Pipe>
struct BinaryStringArray : std::false_type {};

template <auto Array, auto Store>
  requires std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::OnceImpl>
struct BinaryStringArray<Pipeline<Array, Store>>
    : BinaryStringArrayStep<std::remove_cvref_t<decltype(Array)>> {};

template <class Step>
concept TypedScalar =
    TypedNumberStep<Step>::value ||
    is_specialization_v<Step, decode::detail::ScalarCodecImpl> ||
    is_specialization_v<Step, decode::detail::ExtendedValueImpl>;

template <class Pipe>
inline constexpr bool standard_decoder = false;

template <auto Produce, auto Store>
inline constexpr bool standard_decoder<Pipeline<Produce, Store>> =
    TypedStore<std::remove_cv_t<decltype(Store)>> && requires {
      requires std::same_as<typename decltype(Produce)::typed_producer,
                            std::remove_cv_t<decltype(Produce)>>;
    };

template <auto Scan, auto Decode, auto Store>
inline constexpr bool standard_decoder<Pipeline<Scan, Decode, Store>> =
    std::same_as<std::remove_cv_t<decltype(Scan)>, scan::detail::ScanScalar> &&
    TypedScalar<std::remove_cv_t<decltype(Decode)>> &&
    TypedStore<std::remove_cv_t<decltype(Store)>>;

template <auto Scan, auto Src, auto Make, auto Json, auto Toml, auto Yaml,
          auto Utf8, auto Store>
inline constexpr bool
    standard_decoder<Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>> =
        TypedStore<std::remove_cv_t<decltype(Store)>> &&
        IsOwnedTypedStringPipeline<
            Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>, false,
            true>::value;

template <class Pipe>
struct StoredDecoder {
  using generic = StoredDecoder;

  template <class Context>
    requires(!require_fast_paths || !standard_decoder<Pipe>)
  static HOSQ_ALWAYS_INLINE auto invoke(Context& ctx) {
    return Pipe::invoke(ctx);
  }
};

template <auto Store, class T, class Context>
HOSQ_ALWAYS_INLINE void store_decoded(T&& value, Context& ctx) {
  if constexpr (IdentityInput<T>)
    Store(std::forward<T>(value), ctx);
  else
    Pipeline<Store>::invoke(std::forward<T>(value), ctx);
}

// Fuse production with the terminal store. Keep the reader's native view
// projection and the store's duplicate/error handling at their original sites.
template <auto Produce, auto Store>
  requires(use_fast_paths && standard_decoder<Pipeline<Produce, Store>>)
struct StoredDecoder<Pipeline<Produce, Store>> {
  template <class Context>
  static HOSQ_ALWAYS_INLINE void invoke(Context& ctx) {
    store_decoded<Store>(Produce(ctx), ctx);
  }
};

template <auto Scan, auto Decode, class Context>
HOSQ_ALWAYS_INLINE auto read_scalar(Context& ctx) {
  auto view = Scan(ctx);
  using Step = std::remove_cv_t<decltype(Decode)>;
  return Decode(ext::InputView<decltype(view)>::template get<Step>(view, ctx),
                ctx);
}

template <auto Scan, auto Decode, auto Store>
  requires(use_fast_paths && standard_decoder<Pipeline<Scan, Decode, Store>>)
struct StoredDecoder<Pipeline<Scan, Decode, Store>> {
  template <class Context>
  static HOSQ_ALWAYS_INLINE void invoke(Context& ctx) {
    store_decoded<Store>(read_scalar<Scan, Decode>(ctx), ctx);
  }
};

template <auto Scan, auto Src, auto Make, auto Json, auto Toml, auto Yaml,
          auto Utf8, auto Store>
  requires(
      use_fast_paths &&
      standard_decoder<Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>>)
struct StoredDecoder<Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>> {
  template <class Context>
  static HOSQ_ALWAYS_INLINE void invoke(Context& ctx) {
    using R = typename Context::reader_type;
    using Text = decltype(Make(read_scalar<Scan, Src>(ctx)));
    using Source = decltype(read_scalar<Scan, Src>(ctx));
    if constexpr (!IdentityInput<Text> || !IdentityInput<Source>) {
      return Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>::invoke(
          ctx);
    }
    auto text = Make(read_scalar<Scan, Src>(ctx));
    if constexpr (!decltype(Json)::template passthrough<R>)
      text = Json(std::move(text), ctx);
    if constexpr (!decltype(Toml)::template passthrough<R>)
      text = Toml(std::move(text), ctx);
    if constexpr (!decltype(Yaml)::template passthrough<R>)
      text = Yaml(std::move(text), ctx);
    Store(Utf8(std::move(text), ctx), ctx);
  }
};

}  // namespace hosq::detail
