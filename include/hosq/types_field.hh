#pragma once

#include <tuple>
#include <type_traits>

#include "hosq/element.hh"
#include "hosq/entry.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/try.hh"

namespace hosq::types {

enum class FieldOptions : unsigned {
  none = 0,
  allow_missing = 1,
  omit_absent = 2,
};

/// Accept a missing input key in key-based aggregate decoding.
inline constexpr auto allow_missing = FieldOptions::allow_missing;

/// Skip the output member when its outer std::optional is disengaged.
inline constexpr auto omit_absent = FieldOptions::omit_absent;

constexpr auto operator|(FieldOptions lhs, FieldOptions rhs) -> FieldOptions {
  return static_cast<FieldOptions>(static_cast<unsigned>(lhs) |
                                   static_cast<unsigned>(rhs));
}

template <StringLiteral... Names>
struct AliasTag {
  static constexpr std::size_t count = sizeof...(Names);
};

/// Attach one or more alternate input keys to a field. Decoders accept the
/// canonical key or any alias; encoders always emit the canonical key.
template <StringLiteral... Names>
  requires(sizeof...(Names) > 0)
inline constexpr AliasTag<Names...> alias{};

}  // namespace hosq::types

namespace hosq::detail {

constexpr auto has_field_option(types::FieldOptions options,
                                types::FieldOptions option) -> bool {
  return (static_cast<unsigned>(options) & static_cast<unsigned>(option)) != 0;
}

template <class T>
struct IsAliasTag : std::false_type {};

template <StringLiteral... Names>
struct IsAliasTag<types::AliasTag<Names...>> : std::true_type {};

template <auto Opt>
inline constexpr bool is_field_modifier_v =
    std::same_as<std::remove_cvref_t<decltype(Opt)>, types::FieldOptions> ||
    IsAliasTag<std::remove_cvref_t<decltype(Opt)>>::value;

template <auto... Opts>
constexpr auto extract_field_options() -> types::FieldOptions {
  auto result = types::FieldOptions::none;
  (
      [&] {
        if constexpr (std::same_as<std::remove_cvref_t<decltype(Opts)>,
                                   types::FieldOptions>) {
          result = result | Opts;
        }
      }(),
      ...);
  return result;
}

template <StringLiteral... Names>
struct AliasPack {};

template <class T>
struct ToAliasPack {
  using type = AliasPack<>;
};

template <StringLiteral... Names>
struct ToAliasPack<types::AliasTag<Names...>> {
  using type = AliasPack<Names...>;
};

template <class A, class B>
struct ConcatAliasPack;

template <StringLiteral... As, StringLiteral... Bs>
struct ConcatAliasPack<AliasPack<As...>, AliasPack<Bs...>> {
  using type = AliasPack<As..., Bs...>;
};

template <auto... Opts>
struct ExtractAliases {
  using type = AliasPack<>;
};

template <auto First, auto... Rest>
struct ExtractAliases<First, Rest...> {
  using type = typename ConcatAliasPack<
      typename ToAliasPack<std::remove_cvref_t<decltype(First)>>::type,
      typename ExtractAliases<Rest...>::type>::type;
};

template <class Entry, types::FieldOptions Options, StringLiteral... Aliases>
struct PolicyField : Entry {};

template <class E, types::FieldOptions Options, StringLiteral... Aliases>
struct IsEntry<PolicyField<E, Options, Aliases...>> : IsEntry<E> {};
template <class E, types::FieldOptions Options, StringLiteral... Aliases>
struct IsConstKeyEntry<PolicyField<E, Options, Aliases...>>
    : IsConstKeyEntry<E> {};

template <class E, types::FieldOptions Options, StringLiteral... Aliases>
struct IsOptionalField<PolicyField<E, Options, Aliases...>>
    : std::bool_constant<has_field_option(Options, types::allow_missing)> {};
template <class E, types::FieldOptions Options, StringLiteral... Aliases>
struct IsOmitAbsentField<PolicyField<E, Options, Aliases...>>
    : std::bool_constant<has_field_option(Options, types::omit_absent)> {};

// Adapt optional fields to the legacy unordered aggregate traversal without
// making them candidate-dispatch Try types.
template <class E, types::FieldOptions Options, StringLiteral... Aliases>
struct TryBase<PolicyField<E, Options, Aliases...>> {
  using type = PolicyField<E, Options, Aliases...>;
};

template <class E, types::FieldOptions Options, StringLiteral... Aliases>
struct FieldAliases<PolicyField<E, Options, Aliases...>> {
  static constexpr auto literals =
      std::tuple_cat(FieldAliases<E>::literals, std::tuple{Aliases...});
  static constexpr std::size_t count =
      std::tuple_size_v<std::remove_cvref_t<decltype(literals)>>;
};

template <class Entry, types::FieldOptions Options, class Pack>
struct MakeFieldType;

template <class Entry, types::FieldOptions Options>
struct MakeFieldType<Entry, Options, AliasPack<>> {
  using type = std::conditional_t<Options == types::FieldOptions::none, Entry,
                                  PolicyField<Entry, Options>>;
};

template <class Entry, types::FieldOptions Options, StringLiteral... Aliases>
struct MakeFieldType<Entry, Options, AliasPack<Aliases...>> {
  using type = PolicyField<Entry, Options, Aliases...>;
};

}  // namespace hosq::detail

namespace hosq::types {

/// Attach a constant key and member options (FieldOptions and/or t::alias<...>)
/// to the value Elem. A field with default options is exactly the low-level
/// Entry type.
template <StringLiteral K, hosq::detail::ElemT E, auto... Opts>
  requires((hosq::detail::is_field_modifier_v<Opts> && ...) &&
           (!hosq::detail::has_field_option(
                hosq::detail::extract_field_options<Opts...>(), omit_absent) ||
            encode::detail::OptionalT<typename E::storage_type>))
using Field = typename hosq::detail::MakeFieldType<
    Entry<Key<K>, E>, hosq::detail::extract_field_options<Opts...>(),
    typename hosq::detail::ExtractAliases<Opts...>::type>::type;

namespace detail {

template <StringLiteral K, auto Decode, auto Encode = encode::value,
          auto... Opts>
using OnceField =
    Field<K, Elem<Decode | store::once, Encode>, omit_absent, Opts...>;

template <auto Decode>
using ScalarValue = Elem<scan::scalar | Decode | store::assign, encode::value>;

template <StringLiteral K, auto Decode, auto... Opts>
using ScalarField = OnceField<K, scan::scalar | Decode, encode::value, Opts...>;

}  // namespace detail

/// Legacy candidate-dispatch marker; field options do not depend on it.
using hosq::Try;

}  // namespace hosq::types
