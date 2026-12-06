#pragma once

#include <tuple>
#include <type_traits>

#include "hosq/detail/as_tuple.hh"
#include "hosq/fwd.hh"

namespace hosq {
enum class key_order { any, fixed };
}

namespace hosq::detail {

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

template <class T>
struct IsTry : std::false_type {};

template <class T>
struct IsTry<::hosq::Try<T>> : std::true_type {};

template <class T>
concept TryT = IsTry<std::remove_cvref_t<T>>::value;

template <class T>
struct TryBase {};

template <class U>
struct TryBase<::hosq::Try<U>> {
  using type = U;
};

template <class U>
struct FieldAliases<::hosq::Try<U>> : FieldAliases<U> {};

template <class T>
using try_base_t = typename TryBase<std::remove_cvref_t<T>>::type;

template <class T, bool = TryT<T>>
struct EntryBase {
  using type = std::remove_cvref_t<T>;
};

template <class T>
struct EntryBase<T, true> {
  using type = try_base_t<T>;
};

template <class T>
using entry_base_t = typename EntryBase<T>::type;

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
inline constexpr bool fixed_key_order_v = [] {
  if constexpr (requires {
                  std::bool_constant<(T::key_order == key_order::fixed)>{};
                })
    return T::key_order == key_order::fixed;
  return false;
}();

// ----------------------------------------------------------------------
// TryElemTuple
// ----------------------------------------------------------------------
template <class Tuple>
struct TryElemTuple : std::false_type {};

template <class... Ts>
  requires(sizeof...(Ts) > 0 && (TryT<Ts> && ...))
struct TryElemTuple<std::tuple<Ts...>>
    : std::bool_constant<(ElemT<try_base_t<Ts>> && ...)> {};

template <class T>
concept TryElemTupleT = TryElemTuple<std::remove_cvref_t<T>>::value;

template <class T>
concept AsTryElemTupleT = requires(T t) {
  { hosq::detail::as_tuple(t) } -> TryElemTupleT;
};

// ----------------------------------------------------------------------
// TryEntryTuple
// ----------------------------------------------------------------------
template <class Tuple>
struct TryEntryTuple : std::false_type {};

template <class... Ts>
  requires(
      sizeof...(Ts) > 0 &&
      ((TryT<Ts> || IsOptionalField<std::remove_cvref_t<Ts>>::value) && ...))
struct TryEntryTuple<std::tuple<Ts...>>
    : std::bool_constant<(EntryT<try_base_t<Ts>> && ...)> {};

template <class T>
concept TryEntryTupleT = TryEntryTuple<std::remove_cvref_t<T>>::value;

template <class T>
concept AsTryEntryTupleT = requires(T t) {
  { hosq::detail::as_tuple(t) } -> TryEntryTupleT;
};

// ----------------------------------------------------------------------
// DecoderAcceptableType
// ----------------------------------------------------------------------
template <class T>
struct DecoderAcceptableType : std::false_type {};

template <class T>
  requires(ElemT<T> || AsElemTupleT<T> || AsEntryTupleT<T> ||
           AsTryElemTupleT<T> || AsTryEntryTupleT<T> || AsNamedEntryTupleT<T>)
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

// Ordinary decoding must not discard a candidate-selection result. Try
// aggregates have their own dispatcher; regular leaves/tuples require values.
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
    return []<std::size_t... I>(std::index_sequence<I...>) {
      return (RequiredElemT<std::tuple_element_t<I, Tuple>> && ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  } else if constexpr (AsEntryTupleT<T> || AsNamedEntryTupleT<T>) {
    using Tuple = decltype(as_tuple(std::declval<T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) {
      return (required_entry_decoder<std::tuple_element_t<I, Tuple>>() && ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  } else if constexpr (AsTryEntryTupleT<T>) {
    using Tuple = decltype(as_tuple(std::declval<T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) {
      return (
          ([]<class F>() {
            if constexpr (TryT<F>)
              return true;
            else
              return required_entry_decoder<F>();
          }.template
           operator()<std::remove_cvref_t<std::tuple_element_t<I, Tuple>>>()) &&
          ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  } else {
    return true;  // Try element aggregates explicitly consume matching results.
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
