#pragma once

#include <string_view>
#include <type_traits>

#include "hosq/context.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/fwd.hh"
#include "hosq/pipeline/detail/schema_codec.hh"
#include "hosq/string_literal.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::detail {

// Only nested field codecs expose their storage as a public base.
template <class V>
concept NestedValue = std::is_base_of_v<typename V::storage_type, V>;

template <class V>
struct EntryValue {
  [[nodiscard]] auto operator*() -> typename V::storage_type& { return *value_; }

  [[nodiscard]] auto operator*() const -> const typename V::storage_type& {
    return *value_;
  }

  [[nodiscard]] auto operator->() -> typename V::storage_type* {
    return value_.operator->();
  }

  [[nodiscard]] auto operator->() const -> const typename V::storage_type* {
    return value_.operator->();
  }

 protected:
  auto value_elem_ref() -> V& { return value_; }

  [[nodiscard]] auto value_elem_ref() const -> const V& { return value_; }

 private:
  V value_{};
};

template <NestedValue V>
struct NestedEntryValue : V {};

template <NestedValue V>
  requires requires(typename V::storage_type& schema) { schema.value; }
struct NestedEntryValue<V> : V {
  // Elem::value() would otherwise hide a common schema field name.
  using Schema = typename V::storage_type;
  using Schema::value;
};

template <NestedValue V>
struct EntryValue<V> : NestedEntryValue<V> {
 protected:
  auto value_elem_ref() -> V& { return *this; }

  [[nodiscard]] auto value_elem_ref() const -> const V& { return *this; }
};

template <class V>
struct EntryBase : EntryValue<V> {
  using value_type = V;

  template <class R, TryPhase Phase>
  static constexpr bool value_decoder_const_invokable =
      V::template decoder_const_invokable<
          DecodeContext<typename V::storage_type, R, Phase>>;

  template <class W>
  static constexpr bool value_encoder_const_invokable =
      V::template encoder_const_invokable<
          EncodeContext<typename V::storage_type, W>>;
};

}  // namespace hosq::detail

namespace hosq {

namespace detail {

/// Library-internal access to an Entry's key and value Elems. Users read the
/// stored value with `*entry` / `entry->` and the key with `hosq::key(entry)`.
struct EntryAccess;

}  // namespace detail

/// A key–value pair whose Key and Value are Elems or aggregate schemas.
/// Aggregate schemas are stored in Elems built from the existing traversal,
/// decode::to, assignment and value-encoding steps.
///
/// `*entry` and `entry->` reach the value's storage directly.
///
/// The const-invocation flags mirror the underlying key and value codecs.
template <detail::SchemaCodecT Key, detail::SchemaCodecT Value>
struct Entry<Key, Value> : detail::EntryBase<detail::schema_codec_t<Value>> {
  using key_type = detail::schema_codec_t<Key>;
  static constexpr bool is_const_key = false;

  template <class R, TryPhase Phase>
  static constexpr bool key_decoder_const_invokable =
      key_type::template decoder_const_invokable<
          DecodeContext<typename key_type::storage_type, R, Phase>>;

  template <class W>
  static constexpr bool key_encoder_const_invokable =
      key_type::template encoder_const_invokable<
          EncodeContext<typename key_type::storage_type, W>>;

  Entry() = default;

 private:
  friend struct detail::EntryAccess;
  key_type key_{};  // NOLINT
};

template <StringLiteral Key, detail::SchemaCodecT Value>
struct Entry<std::integral_constant<decltype(Key), Key>, Value>
    : detail::EntryBase<detail::schema_codec_t<Value>> {
  using key_type = decltype(Key);
  static constexpr bool is_const_key = true;

  template <class R, TryPhase Phase>
  static constexpr bool key_decoder_const_invokable = true;

  template <class W>
  static constexpr bool key_encoder_const_invokable = true;

  Entry() = default;

  /// The key as a literal, for compile-time dispatch inside the library.
  static constexpr key_type key_literal = Key;

 private:
  friend struct detail::EntryAccess;
};

/// The canonical output name, even when an alias was read.
template <detail::ConstKeyEntryT E>
[[nodiscard]] constexpr auto key(const E&) noexcept -> std::string_view;

/// A dynamic key belongs to its entry. Collections have one key per pair.
template <detail::EntryT E>
  requires(!detail::ConstKeyEntryT<E> && !detail::CollectedEntryT<E>)
[[nodiscard]] auto key(E& entry) -> decltype(auto);

// An Entry is a single schema member, never a record to decompose.
template <detail::EntryT T>
constexpr auto as_tuple(T&) = delete;

template <detail::EntryT T>
constexpr auto as_tuple(const T&) = delete;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

struct EntryAccess {
  template <class K, class V>
  [[nodiscard]] static auto value_elem(Entry<K, V>& e) -> auto&;

  template <class K, class V>
  [[nodiscard]] static auto value_elem(const Entry<K, V>& e) -> const auto&;

  template <class K, class V>
    requires(!Entry<K, V>::is_const_key)
  [[nodiscard]] static auto key_elem(Entry<K, V>& e) -> auto&;

  template <class K, class V>
    requires(!Entry<K, V>::is_const_key)
  [[nodiscard]] static auto key_elem(const Entry<K, V>& e) -> const auto&;
};

}  // namespace hosq::detail

namespace hosq {

template <detail::ConstKeyEntryT E>
constexpr auto key(const E&) noexcept -> std::string_view {
  return E::key_literal.view();
}

template <detail::EntryT E>
  requires(!detail::ConstKeyEntryT<E> && !detail::CollectedEntryT<E>)
inline auto key(E& entry) -> decltype(auto) {
  return *detail::EntryAccess::key_elem(entry);
}

}  // namespace hosq

namespace hosq::detail {

template <class K, class V>
auto EntryAccess::value_elem(Entry<K, V>& e) -> auto& {
  return e.value_elem_ref();
}

template <class K, class V>
auto EntryAccess::value_elem(const Entry<K, V>& e) -> const auto& {
  return e.value_elem_ref();
}

template <class K, class V>
  requires(!Entry<K, V>::is_const_key)
auto EntryAccess::key_elem(Entry<K, V>& e) -> auto& {
  return e.key_;
}

template <class K, class V>
  requires(!Entry<K, V>::is_const_key)
auto EntryAccess::key_elem(const Entry<K, V>& e) -> const auto& {
  return e.key_;
}

}  // namespace hosq::detail
