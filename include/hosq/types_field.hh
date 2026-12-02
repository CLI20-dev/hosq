#pragma once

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

}  // namespace hosq::types

namespace hosq::detail {

constexpr auto has_field_option(types::FieldOptions options,
                                types::FieldOptions option) -> bool {
  return (static_cast<unsigned>(options) & static_cast<unsigned>(option)) != 0;
}

template <class Entry, types::FieldOptions Options>
struct PolicyField : Entry {};

template <class E, types::FieldOptions Options>
struct IsEntry<PolicyField<E, Options>> : IsEntry<E> {};
template <class E, types::FieldOptions Options>
struct IsConstKeyEntry<PolicyField<E, Options>> : IsConstKeyEntry<E> {};

template <class E, types::FieldOptions Options>
struct IsOptionalField<PolicyField<E, Options>>
    : std::bool_constant<has_field_option(Options, types::allow_missing)> {};
template <class E, types::FieldOptions Options>
struct IsOmitAbsentField<PolicyField<E, Options>>
    : std::bool_constant<has_field_option(Options, types::omit_absent)> {};

// Adapt optional fields to the legacy unordered aggregate traversal without
// making them candidate-dispatch Try types.
template <class E, types::FieldOptions Options>
struct TryBase<PolicyField<E, Options>> {
  using type = PolicyField<E, Options>;
};

}  // namespace hosq::detail

namespace hosq::types {

/// Attach a constant key and member options to the value Elem. A field with
/// default options is exactly the low-level Entry type.
template <StringLiteral K, hosq::detail::ElemT E,
          FieldOptions Options = FieldOptions::none>
  requires(!hosq::detail::has_field_option(Options, omit_absent) ||
           encode::detail::OptionalT<typename E::storage_type>)
using Field =
    std::conditional_t<Options == FieldOptions::none, Entry<Key<K>, E>,
                       hosq::detail::PolicyField<Entry<Key<K>, E>, Options>>;

namespace detail {

template <StringLiteral K, auto Decode, auto Encode = encode::value,
          FieldOptions Options = FieldOptions::none>
using OnceField =
    Field<K, Elem<Decode | store::once, Encode>, Options | omit_absent>;

template <auto Decode>
using ScalarValue = Elem<scan::scalar | Decode | store::assign, encode::value>;

template <StringLiteral K, auto Decode,
          FieldOptions Options = FieldOptions::none>
using ScalarField = OnceField<K, scan::scalar | Decode, encode::value, Options>;

}  // namespace detail

/// Legacy candidate-dispatch marker; field options do not depend on it.
using hosq::Try;

}  // namespace hosq::types
