#pragma once

#include <concepts>
#include <cstddef>
#include <ostream>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "hosq/detail/type_traits.hh"
#include "hosq/element.hh"
#include "hosq/entry.hh"
#include "hosq/fwd.hh"
#include "hosq/mapping_value.hh"
#include "hosq/pipeline.hh"
#include "hosq/pipeline/detail/schema_codec.hh"
#include "hosq/pipeline/detail/typed_value.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/typed_containers.hh"
#include "hosq/string_literal.hh"
#include "hosq/types_string.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::types {

template <StringLiteral... Names>
struct AliasTag {
  static constexpr std::size_t count = sizeof...(Names);
  static constexpr auto literals = std::tuple{Names...};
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

// Class NTTP deduction keeps Field<"name", T> and accepts structural matchers.
template <class T>
struct FieldKey {
  T value;

  // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor)
  consteval FieldKey(T v) : value(v) {}

  template <std::size_t N>
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,cppcoreguidelines-explicit-constructor)
  consteval FieldKey(const char (&v)[N]) : value(v) {}

  static constexpr bool pattern = requires(std::string_view key, const T& p) {
    static_cast<bool>(p.match(key));
  };
};

template <std::size_t N>
// NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)
FieldKey(const char (&)[N]) -> FieldKey<StringLiteral<N>>;

enum class FieldKind { required, defaulted, optional };

template <FieldKey K, auto... Tags>
concept FieldOptions = (K.pattern ? sizeof...(Tags) == 0 : (requires {
  typename Key<K.value>;
} && (IsAliasTag<std::remove_cvref_t<decltype(Tags)>>::value && ...)));

template <FieldKey K, RequiredElemT E, FieldKind Kind, auto... Options>
struct OnceField;

}  // namespace hosq::detail

namespace hosq {

/// A required field accepting an Elem or a nested schema. A literal K is static.
/// A matcher K captures one key in hosq::key(field), or one or more sibling
/// pairs when E is types::Mapping<types::String, V>.
template <detail::FieldKey K, detail::RequiredDecoderAcceptableT E,
          auto... Options>
  requires detail::FieldOptions<K, Options...>
using Field =
    typename detail::OnceField<K, detail::schema_codec_t<E>,
                               detail::FieldKind::required, Options...>::type;

/// Keep the explicit initial value when the key is absent.
template <detail::FieldKey K, detail::RequiredDecoderAcceptableT E,
          auto... Options>
  requires(detail::FieldOptions<K, Options...> && !K.pattern)
using Default =
    typename detail::OnceField<K, detail::schema_codec_t<E>,
                               detail::FieldKind::defaulted, Options...>::type;

/// Store an optional value and omit a disengaged field on output.
/// Test presence with if (field), then access the value with field->member.
/// *field exposes the std::optional for assignment, emplace and reset.
template <detail::FieldKey K, detail::RequiredDecoderAcceptableT E,
          auto... Options>
  requires detail::FieldOptions<K, Options...>
using Optional =
    typename detail::OnceField<K, detail::schema_codec_t<E>,
                               detail::FieldKind::optional, Options...>::type;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <class T>
inline constexpr bool field_span = false;
template <class T, std::size_t N>
inline constexpr bool field_span<std::span<T, N>> = true;

template <class Entry, FieldKind Kind, auto... Options>
struct PolicyField : Entry {
  PolicyField()
    requires(Kind != FieldKind::defaulted)
  = default;

  explicit PolicyField(typename Entry::value_type::storage_type initial)
    requires(Kind == FieldKind::defaulted);

 private:
  using Stored = typename Entry::value_type::storage_type;
  static constexpr bool text = std::same_as<Stored, std::string_view>;
  static constexpr bool view = text || field_span<Stored>;
  static constexpr bool mapping = IsMappingValue<Stored>::value;
  static constexpr bool sequence = view || mapping;

 public:
  // Return cheap values directly. Keep *field for explicit storage access.
  // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor)
  operator Stored() const
    requires(std::is_arithmetic_v<Stored> || view)
  {
    return **this;
  }

  auto begin()
    requires sequence
  {
    return (**this).begin();
  }

  auto end()
    requires sequence
  {
    return (**this).end();
  }

  [[nodiscard]] auto begin() const
    requires sequence
  {
    return (**this).begin();
  }

  [[nodiscard]] auto end() const
    requires sequence
  {
    return (**this).end();
  }

  [[nodiscard]] auto size() const
    requires sequence
  {
    return (**this).size();
  }

  [[nodiscard]] auto empty() const
    requires sequence
  {
    return (**this).empty();
  }

  [[nodiscard]] auto operator[](std::size_t i) -> decltype(auto)
    requires view
  {
    return (**this)[i];
  }

  [[nodiscard]] auto operator[](std::size_t i) const -> decltype(auto)
    requires view
  {
    return (**this)[i];
  }

  [[nodiscard]] auto entries() & -> auto&
    requires mapping
  {
    return (**this).entries();
  }

  [[nodiscard]] auto entries() const& -> const auto&
    requires mapping
  {
    return (**this).entries();
  }

  [[nodiscard]] auto substr(std::size_t pos = 0,
                            std::size_t count = std::string_view::npos) const
      -> std::string_view
    requires text
  {
    return (**this).substr(pos, count);
  }

  template <class S>
    requires(text && std::convertible_to<const S&, std::string_view>)
  friend auto operator==(const PolicyField& lhs, const S& rhs) -> bool {
    // String literals use string_view's null-terminated constructor.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay)
    return *lhs == static_cast<std::string_view>(rhs);
  }

  friend auto operator<<(std::ostream& out, const PolicyField& field)
      -> std::ostream&
    requires text
  {
    return out << *field;
  }
};

template <class Entry, auto... Options>
struct PolicyField<Entry, FieldKind::optional, Options...> : Entry {
  PolicyField() = default;

  [[nodiscard]] auto has_value() const noexcept -> bool {
    return (**this).has_value();
  }

  explicit operator bool() const noexcept { return has_value(); }

  // As with std::optional, the caller must check presence before access.
  [[nodiscard]] auto operator->() noexcept { return (**this).operator->(); }

  [[nodiscard]] auto operator->() const noexcept {
    return (**this).operator->();
  }
};

// Avoid hiding schema members such as size, text or entries.
template <class Entry, FieldKind Kind, auto... Options>
  requires NestedValue<typename Entry::value_type>
struct PolicyField<Entry, Kind, Options...> : Entry {
  // Inherited schemas use dot access. Hide both Entry arrow overloads.
  auto operator->() const -> void = delete;

  PolicyField()
    requires(Kind != FieldKind::defaulted)
  = default;

  explicit PolicyField(typename Entry::value_type::storage_type initial)
    requires(Kind == FieldKind::defaulted)
  {
    **this = std::move(initial);
  }
};

template <class E, FieldKind Kind, auto... Options>
struct IsEntry<PolicyField<E, Kind, Options...>> : IsEntry<E> {};

template <class E, FieldKind Kind, auto... Options>
struct IsConstKeyEntry<PolicyField<E, Kind, Options...>> : IsConstKeyEntry<E> {};

template <class E, FieldKind Kind, auto... Options>
struct IsOptionalField<PolicyField<E, Kind, Options...>>
    : std::bool_constant<Kind == FieldKind::defaulted ||
                         Kind == FieldKind::optional> {};

template <class E, auto... Options>
struct IsOmitAbsentField<PolicyField<E, FieldKind::optional, Options...>>
    : std::true_type {};

template <class E, FieldKind Kind, auto... Options>
struct FieldAliases<PolicyField<E, Kind, Options...>> {
  static constexpr auto literals = std::tuple_cat(Options.literals...);
  static constexpr auto count = std::tuple_size_v<decltype(literals)>;
};

// A collection spans sibling members. The keys live in the pairs, so there
// is no single key and no separate key slot on the field.
template <class Value, class Item>
struct CollectedMembers : Value {
  using key_type = types::String;
  using value_type = Value;
  using collected_item = Item;
  using member_encoder = encode::detail::TypedMappingImpl<key_type, Item>;
  static constexpr bool is_const_key = false;
};

template <class E, class Step>
struct CollectedItem {};

template <class E, ElemT Item>
  requires std::same_as<
      E, Elem<decode::mapping<types::String, Item> | store::assign,
              step<encode::detail::TypedMappingImpl<types::String, Item>>>>
struct CollectedItem<E, decode::detail::TypedMappingImpl<types::String, Item>> {
  using type = Item;
};

template <class E, class Pipe = typename E::decoder_type>
struct PatternMapping {};

template <class E, auto Step, auto Store>
struct PatternMapping<E, Pipeline<Step, Store>>
    : CollectedItem<E, std::remove_cv_t<decltype(Step)>> {};

template <class V, class Item>
struct IsEntry<CollectedMembers<V, Item>> : std::true_type {};

template <class T, FieldKind Kind, FieldKey K>
  requires(K.pattern)
struct FieldAliases<PolicyField<T, Kind, K>> {
  static constexpr auto literals = std::tuple{};
  static constexpr std::size_t count = 0;

  static auto matches(std::string_view key) -> bool {
    return static_cast<bool>(K.value.match(key));
  }
};

template <FieldKey K, RequiredElemT E, FieldKind Kind, auto... Options>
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
  using type = typename decltype([]() -> auto {
    if constexpr (K.pattern && requires { typename PatternMapping<E>::type; })
      return std::type_identity<PolicyField<
          CollectedMembers<Value, typename PatternMapping<E>::type>, Kind, K>>{};
    else if constexpr (K.pattern)
      return std::type_identity<
          PolicyField<Entry<types::String, Value>, Kind, K>>{};
    else
      return std::type_identity<
          PolicyField<Entry<Key<K.value>, Value>, Kind, Options...>>{};
  }())::type;
};

template <class Entry, FieldKind Kind, auto... Options>
inline PolicyField<Entry, Kind, Options...>::PolicyField(
    typename Entry::value_type::storage_type initial)
  requires(Kind == FieldKind::defaulted)
{
  **this = std::move(initial);
}

}  // namespace hosq::detail
