#pragma once

#include <concepts>
#include <optional>
#include <type_traits>

#include "hosq/entry.hh"
#include "hosq/try.hh"

namespace hosq::types::presence {

/// Member presence is independent of accepted values. The Elem determines
/// which values a present field can decode.
struct Required {
  static constexpr bool allows_missing = false;
};

struct Optional {
  static constexpr bool allows_missing = true;
};

}  // namespace hosq::types::presence

namespace hosq::encode {

struct AlwaysEmit {
  template <class T>
  static constexpr auto should_emit(const T&) -> bool {
    return true;
  }
};

/// Omit the whole member when its outer optional is disengaged.
struct OmitAbsent {
  template <class T>
  static constexpr auto should_emit(const std::optional<T>& value) -> bool {
    return value.has_value();
  }
};

}  // namespace hosq::encode

namespace hosq::detail {

/// Keep field policy independent of the candidate-dispatch Try marker.
template <class Entry, class Presence, class Emit>
struct PolicyField : Entry {
  using presence_policy = Presence;
  using emit_policy = Emit;
};

template <class E, class P, class Emit>
struct IsEntry<PolicyField<E, P, Emit>> : IsEntry<E> {};
template <class E, class P, class Emit>
struct IsConstKeyEntry<PolicyField<E, P, Emit>> : IsConstKeyEntry<E> {};

template <class E, class P, class Emit>
struct IsOptionalField<PolicyField<E, P, Emit>>
    : std::bool_constant<P::allows_missing> {};
// Adapt optional fields to the legacy unordered aggregate traversal without
// making presence fields candidate-dispatch Try types.
template <class E, class P, class Emit>
struct TryBase<PolicyField<E, P, Emit>> {
  using type = PolicyField<E, P, Emit>;
};

}  // namespace hosq::detail

namespace hosq::types {

/// Attach a constant key and independent decode-presence and emission policies.
/// The default policies preserve the exact low-level Entry type.
template <StringLiteral K, hosq::detail::ElemT E,
          class Presence = presence::Required, class Emit = encode::AlwaysEmit>
  requires requires(const typename E::storage_type& value) {
    { Emit::should_emit(value) } -> std::same_as<bool>;
  }
using Field = std::conditional_t<
    std::same_as<Presence, presence::Required> &&
        std::same_as<Emit, encode::AlwaysEmit>,
    Entry<Key<K>, E>,
    hosq::detail::PolicyField<Entry<Key<K>, E>, Presence, Emit>>;

/// Legacy candidate-dispatch marker; Field presence does not depend on it.
using hosq::Try;

}  // namespace hosq::types
