#pragma once

#include <concepts>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/detail/as_tuple.hh"
#include "hosq/fwd.hh"

namespace hosq::detail {

template <class T, template <class...> class Template>
inline constexpr bool is_specialization_v = false;

template <template <class...> class Template, class... Args>
inline constexpr bool is_specialization_v<Template<Args...>, Template> = true;

// Contiguous storage understood by the direct document writers.
template <class T>
inline constexpr bool is_writer_sequence_v = is_specialization_v<T, std::vector>;

template <class T>
inline constexpr bool is_writer_sequence_v<std::span<const T>> = true;

template <class T>
concept WriterText =
    std::same_as<T, std::string> || std::same_as<T, std::string_view>;

template <class T>
concept Number = (std::integral<std::remove_cvref_t<T>> &&
                  !std::same_as<std::remove_cvref_t<T>, bool>) ||
                 std::floating_point<std::remove_cvref_t<T>>;

/// Always-false helper for static_assert inside unreachable `constexpr if`
/// branches.
template <class Head>
static constexpr bool always_false = false;

// ----------------------------------------------------------------------
// Elem
// ----------------------------------------------------------------------
template <class T>
struct IsElem : std::false_type {};

template <auto Decoder, auto Encoder>
struct IsElem<::hosq::Elem<Decoder, Encoder>> : std::true_type {};

template <class T>
concept ElemT = IsElem<std::remove_cvref_t<T>>::value;

// ----------------------------------------------------------------------
// ElemTuple
// ----------------------------------------------------------------------
template <class Tuple>
struct ElemTuple : std::false_type {};

template <class... Ts>
struct ElemTuple<std::tuple<Ts...>>
    : std::bool_constant<(sizeof...(Ts) > 0) && (ElemT<Ts> && ...)> {};

template <class T>
concept ElemTupleT = ElemTuple<std::remove_cvref_t<T>>::value;

template <class T>
concept AsElemTupleT = requires(T t) {
  { hosq::detail::as_tuple(t) } -> ElemTupleT;
};

// ----------------------------------------------------------------------
// Entry
// ----------------------------------------------------------------------
template <class T>
struct IsEntry : std::false_type {};

template <class Key, class Value>
struct IsEntry<::hosq::Entry<Key, Value>> : std::true_type {};

template <class T>
concept EntryT = IsEntry<std::remove_cvref_t<T>>::value;

// ----------------------------------------------------------------------
// EntryTuple
// ----------------------------------------------------------------------
template <class Tuple>
struct EntryTuple : std::false_type {};

template <class T>
struct IsConstKeyEntry : std::false_type {};

template <StringLiteral K, class Value>
struct IsConstKeyEntry<::hosq::Entry<::hosq::Key<K>, Value>> : std::true_type {};

template <class T>
concept ConstKeyEntryT = IsConstKeyEntry<std::remove_cvref_t<T>>::value;

template <class T>
struct IsOptionalField : std::false_type {};

template <class T>
struct IsOmitAbsentField : std::false_type {};

template <class T>
struct FieldAliases {
  static constexpr std::size_t count = 0;
  static constexpr auto literals = std::tuple<>{};
};

template <class T>
inline constexpr bool has_field_aliases_v =
    FieldAliases<std::remove_cvref_t<T>>::count > 0;

template <class Tuple>
struct TupleHasAliases : std::false_type {};

template <class... Ts>
struct TupleHasAliases<std::tuple<Ts...>>
    : std::bool_constant<(has_field_aliases_v<Ts> || ...)> {};

template <class Tuple>
inline constexpr bool tuple_has_aliases_v =
    TupleHasAliases<std::remove_cvref_t<Tuple>>::value;

template <class... Ts>
struct EntryTuple<std::tuple<Ts...>>
    : std::bool_constant<(sizeof...(Ts) > 0) && (EntryT<Ts> && ...) &&
                         (!IsOptionalField<std::remove_cvref_t<Ts>>::value &&
                          ...)> {};

template <class T>
concept EntryTupleT = EntryTuple<std::remove_cvref_t<T>>::value;

template <class T>
concept AsEntryTupleT = requires(T t) {
  { hosq::detail::as_tuple(t) } -> EntryTupleT;
};

// Plain named fields describe an object, independently of key order.
template <class T>
struct NamedEntryTuple : std::false_type {};

template <class... Fields>
struct NamedEntryTuple<std::tuple<Fields...>>
    : std::bool_constant<sizeof...(Fields) != 0 &&
                         (ConstKeyEntryT<Fields> && ...)> {};

template <class T>
concept AsNamedEntryTupleT = requires(T& t) {
  requires NamedEntryTuple<
      std::remove_cvref_t<decltype(hosq::detail::as_tuple(t))>>::value;
};

template <class T>
concept ObjectSchemaT = AsEntryTupleT<T> || AsNamedEntryTupleT<T>;

// ----------------------------------------------------------------------
// DecoderAcceptableType
// ----------------------------------------------------------------------
template <class T>
struct DecoderAcceptableType : std::false_type {};

template <class T>
  requires(ElemT<T> || AsElemTupleT<T> || ObjectSchemaT<T>)
struct DecoderAcceptableType<T> : std::true_type {};

template <class T>
concept DecoderAcceptableT = DecoderAcceptableType<T>::value;

// ----------------------------------------------------------------------
// MatchResult
// ----------------------------------------------------------------------
template <class T>
struct IsMatchResult : std::false_type {};

template <class T>
struct IsMatchResult<MatchResult<T>> : std::true_type {
  using value_type = T;
};

template <class T>
concept MatchResultT = IsMatchResult<std::remove_cvref_t<T>>::value;

// Ordinary decoding must not discard a candidate-selection result.
template <class E>
concept RequiredElemT =
    ElemT<E> &&
    std::same_as<typename std::remove_cvref_t<E>::decoder_terminal, void>;

template <class Entry>
consteval auto required_entry_decoder() -> bool {
  using E = std::remove_cvref_t<Entry>;
  if constexpr (ConstKeyEntryT<E>)
    return RequiredElemT<typename E::value_type>;
  else
    return RequiredElemT<typename E::key_type> &&
           RequiredElemT<typename E::value_type>;
}

template <class T>
consteval auto required_decoder_acceptable() -> bool {
  if constexpr (!DecoderAcceptableT<T>) {
    return false;
  } else if constexpr (ElemT<T>) {
    return RequiredElemT<T>;
  } else if constexpr (AsElemTupleT<T>) {
    using Tuple = decltype(as_tuple(std::declval<T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) -> auto {
      return (RequiredElemT<std::tuple_element_t<I, Tuple>> && ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  } else {
    using Tuple = decltype(as_tuple(std::declval<T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) -> auto {
      return (required_entry_decoder<std::tuple_element_t<I, Tuple>>() && ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  }
}

template <class T>
concept RequiredDecoderAcceptableT = required_decoder_acceptable<T>();

// ----------------------------------------------------------------------
// MatchResult
// ----------------------------------------------------------------------
template <class T, class = void>
struct GetAdditionalProperty {
  using type = std::tuple<>;
};

template <class T>
struct GetAdditionalProperty<T, std::void_t<typename T::additional_property>> {
  using type = typename T::additional_property;
};

template <class T>
using get_additional_property_t =
    typename GetAdditionalProperty<std::remove_cvref_t<T>>::type;

}  // namespace hosq::detail
