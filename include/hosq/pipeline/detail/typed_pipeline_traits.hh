#pragma once

#include <concepts>
#include <string>
#include <type_traits>

#include "hosq/detail/type_traits.hh"
#include "hosq/fwd.hh"
#include "hosq/reader_base.hh"

namespace hosq::decode::detail {

struct StringSourceImpl;

template <class>
struct ScalarCodecImpl;

template <Format>
struct UnescapeStringImpl;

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

namespace hosq::validate::detail {

struct Utf8Impl;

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

template <class Pipe, bool AllowWithoutYaml = false>
struct IsOwnedTypedStringPipeline : std::false_type {};

template <auto Scan, auto Src, auto Make, auto JsonUnesc, auto TomlUnesc,
          auto Utf8, auto Store>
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
                        validate::detail::Utf8Impl> &&
           (std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::OnceImpl> ||
            std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::AssignImpl>))
struct IsOwnedTypedStringPipeline<
    Pipeline<Scan, Src, Make, JsonUnesc, TomlUnesc, Utf8, Store>, true>
    : std::true_type {
  static constexpr bool is_once =
      std::same_as<std::remove_cvref_t<decltype(Store)>,
                   store::detail::OnceImpl>;
};

template <auto Scan, auto Src, auto Make, auto Json, auto Toml, auto Yaml,
          auto Utf8, auto Store, bool AllowWithoutYaml>
  requires std::same_as<std::remove_cvref_t<decltype(Yaml)>,
                        decode::detail::UnescapeStringImpl<Format::yaml>>
struct IsOwnedTypedStringPipeline<
    Pipeline<Scan, Src, Make, Json, Toml, Yaml, Utf8, Store>, AllowWithoutYaml>
    : IsOwnedTypedStringPipeline<
          Pipeline<Scan, Src, Make, Json, Toml, Utf8, Store>, true> {};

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

}  // namespace hosq::detail
