#pragma once

#include <concepts>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "hosq/detail/type_traits.hh"
#include "hosq/element.hh"
#include "hosq/entry.hh"
#include "hosq/pipeline.hh"
#include "hosq/pipeline/detail/typed_value.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/string_literal.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::types {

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

template <class T>
struct IsAliasTag : std::false_type {};

template <StringLiteral... Names>
struct IsAliasTag<types::AliasTag<Names...>> : std::true_type {};

enum class FieldKind { required, defaulted, optional };

template <auto... Tags>
concept FieldAliasesOnly =
    (IsAliasTag<std::remove_cvref_t<decltype(Tags)>>::value && ...);

template <StringLiteral K, RequiredElemT E, FieldKind Kind, auto... Aliases>
struct OnceField;

}  // namespace hosq::detail

namespace hosq {

/// A required field storing E's value directly.
template <StringLiteral K, detail::RequiredElemT E, auto... Aliases>
  requires detail::FieldAliasesOnly<Aliases...>
using Field = typename detail::OnceField<K, E, detail::FieldKind::required,
                                         Aliases...>::type;

/// Keep the explicit initial value when the key is absent.
template <StringLiteral K, detail::RequiredElemT E, auto... Aliases>
  requires detail::FieldAliasesOnly<Aliases...>
using Default = typename detail::OnceField<K, E, detail::FieldKind::defaulted,
                                           Aliases...>::type;

/// Store an optional value and omit a disengaged field on output.
template <StringLiteral K, detail::RequiredElemT E, auto... Aliases>
  requires detail::FieldAliasesOnly<Aliases...>
using Optional = typename detail::OnceField<K, E, detail::FieldKind::optional,
                                            Aliases...>::type;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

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

template <class Entry, FieldKind Kind, StringLiteral... Aliases>
struct PolicyField : Entry {
  PolicyField()
    requires(Kind != FieldKind::defaulted)
  = default;

  explicit PolicyField(typename Entry::value_type::storage_type initial)
    requires(Kind == FieldKind::defaulted);
};

template <class E, FieldKind Kind, StringLiteral... Aliases>
struct IsEntry<PolicyField<E, Kind, Aliases...>> : IsEntry<E> {};

template <class E, FieldKind Kind, StringLiteral... Aliases>
struct IsConstKeyEntry<PolicyField<E, Kind, Aliases...>> : IsConstKeyEntry<E> {};

template <class E, FieldKind Kind, StringLiteral... Aliases>
struct IsOptionalField<PolicyField<E, Kind, Aliases...>>
    : std::bool_constant<Kind == FieldKind::defaulted ||
                         Kind == FieldKind::optional> {};

template <class E, StringLiteral... Aliases>
struct IsOmitAbsentField<PolicyField<E, FieldKind::optional, Aliases...>>
    : std::true_type {};

template <class E, FieldKind Kind, StringLiteral... Aliases>
struct FieldAliases<PolicyField<E, Kind, Aliases...>> {
  static constexpr auto literals = std::tuple{Aliases...};
  static constexpr std::size_t count = sizeof...(Aliases);
};

template <class Entry, FieldKind Kind, class Pack>
struct MakeFieldType;

template <class Entry, FieldKind Kind, StringLiteral... Aliases>
struct MakeFieldType<Entry, Kind, AliasPack<Aliases...>> {
  using type = PolicyField<Entry, Kind, Aliases...>;
};

template <StringLiteral K, RequiredElemT E, FieldKind Kind, auto... Aliases>
struct OnceField {
  using Store = std::conditional_t<Kind == FieldKind::optional,
                                   store::detail::OptionalOnceImpl,
                                   store::detail::OnceImpl>;
  static constexpr auto encoder = []() -> auto {
    if constexpr (Kind == FieldKind::optional)
      return step<encode::detail::TypedOptionalImpl<E>>;
    else
      return typename E::encoder_type{};
  }();
  using Value =
      Elem<decode::detail::value_decoder<E>(typename E::decoder_type{}) |
               step<Store>,
           encoder>;
  using type =
      typename MakeFieldType<Entry<Key<K>, Value>, Kind,
                             typename ExtractAliases<Aliases...>::type>::type;
};

template <class Entry, FieldKind Kind, StringLiteral... Aliases>
inline PolicyField<Entry, Kind, Aliases...>::PolicyField(
    typename Entry::value_type::storage_type initial)
  requires(Kind == FieldKind::defaulted)
{
  **this = std::move(initial);
}

}  // namespace hosq::detail
