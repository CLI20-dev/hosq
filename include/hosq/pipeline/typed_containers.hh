#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/decode_outcome.hh"
#include "hosq/element.hh"
#include "hosq/entry.hh"
#include "hosq/map.hh"
#include "hosq/mapping_value.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/typed_decode.hh"
#include "hosq/pipeline_util.hh"
#include "hosq/try.hh"

namespace hosq::detail {

template <class T>
struct IsContainerTuple : std::false_type {};
template <class... T>
struct IsContainerTuple<std::tuple<T...>> : std::true_type {};

template <class T>
auto container_tuple(T& value) {
  if constexpr (IsContainerTuple<std::remove_cvref_t<T>>::value)
    return std::apply([](auto&... field) { return std::tie(field...); }, value);
  else
    return as_tuple(value);
}

template <class T, class Context>
auto container_error(Context& ctx, ErrorCode code, std::string_view detail)
    -> T {
  ::hosq::detail::report_reader_error(
      ctx.reader(), ctx.reader_state(),
      ::hosq::detail::ErrorInfo{
          code, ctx.reader().current_token(ctx.reader_state()).offset, detail});
  return T{};
}

template <ElemT E, ReaderConcept R>
auto decode_container_into(E& element, R& reader, typename R::state_type& state)
    -> void {
  DecodeContext<typename E::storage_type, R, TryPhase::first> ctx{
      element.storage(), reader, state};
  (void)invoke_required_decode(element, ctx);
}

template <ElemT E, ReaderConcept R>
auto decode_container_element(R& reader, typename R::state_type& state) ->
    typename E::storage_type {
  E element;
  decode_container_into(element, reader, state);
  return std::move(element.storage());
}

template <ElemT E, class Value, WriterConcept W>
auto encode_container_element(const Value& value, W& writer) -> bool {
  if constexpr (std::same_as<typename E::encoder_type,
                             std::remove_cvref_t<decltype(noop_encoder)>>) {
    return encode_error(
        writer, ErrorCode::unsupported_type,
        "noop_encoder is reader-only; provide an encoder pipeline");
  } else if constexpr (!std::same_as<std::remove_cvref_t<Value>,
                                     typename E::storage_type>) {
    // vector<bool> exposes proxy references rather than bool references.
    const typename E::storage_type materialized(value);
    return encode_container_element<E>(materialized, writer);
  } else {
    // Match Encoder's const-facing interface while permitting mutable custom
    // contexts. Container encoders invoke the Elem pipeline, not storage
    // guessing.
    auto& storage = const_cast<typename E::storage_type&>(value);  // NOLINT
    EncodeContext<typename E::storage_type, W> ctx{storage, writer};
    invoke_stored_encoder<typename E::encoder_type>(value, ctx);
    return ::hosq::detail::writer_error(writer).is_ok();
  }
}

// Semantic equality for typed mapping keys. Objects compare by member rather
// than input order; nested arrays and aggregates need no user-defined
// operator==.
template <class T>
auto container_equal(const T& a, const T& b) -> bool {
  using U = std::remove_cvref_t<T>;
  if constexpr (ElemT<U>) {
    return container_equal(a.value(), b.value());
  } else if constexpr (EntryT<U> || TryT<U>) {
    return container_equal(*a, *b);
  } else if constexpr (IsEncodeOptional<U>::value) {
    return a.has_value() == b.has_value() && (!a || container_equal(*a, *b));
  } else if constexpr (IsMappingValue<U>::value) {
    if (a.size() != b.size()) return false;
    for (const auto& [key, value] : a) {
      bool found = false;
      for (const auto& [other_key, other_value] : b)
        if (container_equal(key, other_key) &&
            container_equal(value, other_value)) {
          found = true;
          break;
        }
      if (!found) return false;
    }
    return true;
  } else if constexpr (IsEncodeMap<U>::value) {
    if (a.keys().size() != a.values().size() ||
        b.keys().size() != b.values().size() ||
        a.keys().size() != b.keys().size() ||
        a.values().size() != b.values().size())
      return false;
    for (std::size_t i = 0; i < a.keys().size(); ++i) {
      bool found = false;
      for (std::size_t j = 0; j < b.keys().size(); ++j)
        if (container_equal(a.keys()[i], b.keys()[j]) &&
            container_equal(a.values()[i], b.values()[j])) {
          found = true;
          break;
        }
      if (!found) return false;
    }
    return true;
  } else if constexpr (std::ranges::range<const U> &&
                       !std::convertible_to<const U&, std::string_view>) {
    return std::ranges::equal(a, b, [](const auto& x, const auto& y) {
      return container_equal(x, y);
    });
  } else if constexpr (requires {
                         { a == b } -> std::convertible_to<bool>;
                       }) {
    return a == b;
  } else {
    const auto at = container_tuple(a);
    const auto bt = container_tuple(b);
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return (container_equal(std::get<I>(at), std::get<I>(bt)) && ...);
    }(std::make_index_sequence<std::tuple_size_v<decltype(at)>>{});
  }
}

template <class T>
concept HashableScalarKeyT =
    std::same_as<std::remove_cvref_t<T>, std::string> ||
    std::same_as<std::remove_cvref_t<T>, std::string_view> ||
    std::integral<std::remove_cvref_t<T>>;

template <HashableScalarKeyT Key>
auto hash_scalar_key(const Key& key) noexcept -> std::size_t {
  using U = std::remove_cvref_t<Key>;
  if constexpr (std::same_as<U, std::string> ||
                std::same_as<U, std::string_view>) {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : key) {
      h ^= c;
      h *= 1099511628211ULL;
    }
    return static_cast<std::size_t>(h);
  } else {
    std::uint64_t x = static_cast<std::uint64_t>(key);
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return static_cast<std::size_t>(x ^ (x >> 31));
  }
}

struct LazyScalarKeyIndex {
  static constexpr std::size_t kThreshold = 32;
  static constexpr std::size_t kAbsent = std::numeric_limits<std::size_t>::max();
  std::vector<std::size_t> buckets;

  template <class Key, class GetKey>
  auto contains(const Key& key, std::size_t count, GetKey&& get_key) const
      -> bool {
    if (buckets.empty()) {
      for (std::size_t i = 0; i < count; ++i) {
        if (get_key(i) == key) return true;
      }
      return false;
    }
    const std::size_t mask = buckets.size() - 1;
    std::size_t slot = hash_scalar_key(key) & mask;
    while (true) {
      const std::size_t idx = buckets[slot];
      if (idx == kAbsent) return false;
      if (get_key(idx) == key) return true;
      slot = (slot + 1) & mask;
    }
  }

  template <class GetKey>
  void rebuild(std::size_t count, std::size_t new_size, GetKey&& get_key) {
    buckets.assign(new_size, kAbsent);
    const std::size_t mask = new_size - 1;
    for (std::size_t i = 0; i < count; ++i) {
      std::size_t slot = hash_scalar_key(get_key(i)) & mask;
      while (buckets[slot] != kAbsent) slot = (slot + 1) & mask;
      buckets[slot] = i;
    }
  }

  template <class GetKey>
  void on_insert(std::size_t new_idx, GetKey&& get_key) {
    const std::size_t new_count = new_idx + 1;
    if (!buckets.empty()) {
      if (new_count * 2 > buckets.size()) {
        rebuild(new_count, buckets.size() * 2, get_key);
      } else {
        const std::size_t mask = buckets.size() - 1;
        std::size_t slot = hash_scalar_key(get_key(new_idx)) & mask;
        while (buckets[slot] != kAbsent) slot = (slot + 1) & mask;
        buckets[slot] = new_idx;
      }
    } else if (new_count >= kThreshold) {
      rebuild(new_count, kThreshold * 2, get_key);
    }
  }
};

template <class Keys>
auto duplicate_key_index(const Keys& keys) -> std::optional<std::size_t> {
  using KeyT = std::remove_cvref_t<decltype(keys[0])>;
  if constexpr (HashableScalarKeyT<KeyT>) {
    LazyScalarKeyIndex index;
    auto get_key = [&](std::size_t i) -> const auto& { return keys[i]; };
    for (std::size_t i = 0; i < keys.size(); ++i) {
      if (index.contains(keys[i], i, get_key)) return i;
      index.on_insert(i, get_key);
    }
    return std::nullopt;
  } else {
    for (std::size_t i = 0; i < keys.size(); ++i)
      for (std::size_t j = 0; j < i; ++j)
        if (container_equal(keys[i], keys[j])) return i;
    return std::nullopt;
  }
}

}  // namespace hosq::detail

namespace hosq::decode::detail {

template <hosq::detail::ElemT E>
struct TypedArrayImpl {
  static_assert(
      hosq::detail::RequiredElemT<E>,
      "typed Array elements cannot be matching pipelines; use Try dispatch");
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> std::vector<typename E::storage_type> {
    using Result = std::vector<typename E::storage_type>;
    auto& reader = ctx.reader();
    auto& state = ctx.reader_state();
    Result result;
    if (::hosq::detail::reader_error(reader, state)) return result;
    if (reader.current_token(state).type != TokenType::ArrayBegin)
      return hosq::detail::container_error<Result>(ctx, ErrorCode::type_mismatch,
                                                   "typed array expected array");
    if constexpr (requires {
                    ext::DecodeSemanticScalar<typename Context::reader_type>::
                        template try_read_typed_array<E>(reader, state, result);
                  }) {
      if (ext::DecodeSemanticScalar<typename Context::reader_type>::
              template try_read_typed_array<E>(reader, state, result))
        return result;
    }
    using Reader = typename Context::reader_type;
    using Item = typename E::storage_type;
    if constexpr (requires {
                    {
                      ext::DecodeArraySizeHint<Reader, Item>{}(state)
                    } -> std::same_as<std::size_t>;
                  }) {
      result.reserve(ext::DecodeArraySizeHint<Reader, Item>{}(state));
    }
    while (hosq::next_token<Expect::next_element_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ArrayEnd) break;
      if constexpr (!std::same_as<typename E::storage_type, bool>) {
        auto& slot = result.emplace_back();
        using ElemCtx = DecodeContext<typename E::storage_type,
                                      std::remove_cvref_t<decltype(reader)>,
                                      TryPhase::first>;
        ElemCtx elem_ctx{slot, reader, state};
        using Dec = typename E::decoder_type;
        if constexpr (E::template decoder_const_invokable<ElemCtx>) {
          using Raw = decltype(Dec::invoke(std::declval<const ElemCtx&>()));
          static_assert(!hosq::detail::MatchResultT<Raw>,
                        "matching pipeline is only allowed inside Try");
          (void)Dec::invoke(static_cast<const ElemCtx&>(elem_ctx));
        } else {
          using Raw = decltype(Dec::invoke(std::declval<ElemCtx&>()));
          static_assert(!hosq::detail::MatchResultT<Raw>,
                        "matching pipeline is only allowed inside Try");
          (void)Dec::invoke(elem_ctx);
        }
        if (::hosq::detail::reader_error(reader, state)) {
          result.pop_back();
          break;
        }
      } else {
        auto item = hosq::detail::decode_container_element<E>(reader, state);
        if (::hosq::detail::reader_error(reader, state)) break;
        result.push_back(std::move(item));
      }
    }
    return result;
  }
};

template <hosq::detail::ElemT K, hosq::detail::ElemT V>
struct TypedMappingImpl {
  static_assert(hosq::detail::RequiredElemT<K> && hosq::detail::RequiredElemT<V>,
                "typed Mapping keys/values cannot be matching pipelines");
  using result_type =
      MappingValue<typename K::storage_type, typename V::storage_type>;
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> result_type {
    auto& reader = ctx.reader();
    auto& state = ctx.reader_state();
    result_type result;
    if (::hosq::detail::reader_error(reader, state)) return result;
    if (reader.current_token(state).type != TokenType::ObjectBegin)
      return hosq::detail::container_error<result_type>(
          ctx, ErrorCode::type_mismatch, "typed mapping expected object");
    hosq::detail::LazyScalarKeyIndex key_index;
    auto get_key = [&](std::size_t i) -> const auto& {
      return result.entries()[i].first;
    };
    while (hosq::next_token<Expect::next_member_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ObjectEnd) break;
      auto key = hosq::detail::decode_container_element<K>(reader, state);
      if (::hosq::detail::reader_error(reader, state)) break;
      if constexpr (hosq::detail::HashableScalarKeyT<typename K::storage_type>) {
        if (key_index.contains(key, result.size(), get_key))
          return hosq::detail::container_error<result_type>(
              ctx, ErrorCode::duplicate_member,
              "typed mapping has duplicate key");
      } else {
        for (const auto& entry : result) {
          if (hosq::detail::container_equal(entry.first, key))
            return hosq::detail::container_error<result_type>(
                ctx, ErrorCode::duplicate_member,
                "typed mapping has duplicate key");
        }
      }
      if (!hosq::next_token<Expect::member_value>(reader, state)) break;
      auto value = hosq::detail::decode_container_element<V>(reader, state);
      if (::hosq::detail::reader_error(reader, state)) break;
      const std::size_t idx = result.size();
      result.emplace_back(std::move(key), std::move(value));
      if constexpr (hosq::detail::HashableScalarKeyT<typename K::storage_type>) {
        key_index.on_insert(idx, get_key);
      }
    }
    return result;
  }
};

template <hosq::detail::ElemT E>
struct TypedValueImpl {
  static_assert(hosq::detail::RequiredElemT<E>,
                "optional values cannot be matching pipelines");

  using result_type = typename E::storage_type;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> result_type {
    return hosq::detail::decode_container_element<E>(ctx.reader(),
                                                     ctx.reader_state());
  }
};

template <hosq::detail::ElemT E>
struct TypedOptionalImpl {
  using result_type = std::optional<typename TypedValueImpl<E>::result_type>;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> result_type {
    auto result = TypedValueImpl<E>{}(ctx);
    if (::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()))
      return std::nullopt;
    return result;
  }
};

}  // namespace hosq::decode::detail

namespace hosq::decode {
/// Value-returning strict container pipelines; append store::assign/once as
/// needed.
template <hosq::detail::ElemT E>
inline constexpr auto array = step<detail::TypedArrayImpl<E>>;
template <hosq::detail::ElemT K, hosq::detail::ElemT V>
inline constexpr auto mapping = step<detail::TypedMappingImpl<K, V>>;
template <hosq::detail::ElemT E>
inline constexpr auto optional = step<detail::TypedOptionalImpl<E>>;
}  // namespace hosq::decode

namespace hosq::encode::detail {

template <hosq::detail::ElemT E>
struct TypedArrayImpl {
  using element_type = E;
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const std::vector<typename E::storage_type>& value,
                  Context& ctx) const -> void {
    auto& writer = ctx.writer();
    if (!hosq::detail::encode_token(writer, TokenType::ArrayBegin)) return;
    for (std::size_t i = 0; i < value.size(); ++i)
      if (!hosq::encode_at(
              writer, [&] { return PathSegment::element(i); },
              [&] {
                return hosq::detail::encode_container_element<E>(value[i],
                                                                 writer);
              }))
        return;
    (void)hosq::detail::encode_token(writer, TokenType::ArrayEnd);
  }
};

template <hosq::detail::ElemT K, hosq::detail::ElemT V>
struct TypedMappingImpl {
  using value_type =
      MappingValue<typename K::storage_type, typename V::storage_type>;
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const value_type& value, Context& ctx) const -> void {
    auto& writer = ctx.writer();
    if (const auto index = hosq::detail::duplicate_key_index(value.entries() |
                                                             std::views::keys)) {
      (void)hosq::encode_at(
          writer, [&] { return PathSegment::key_at(*index); },
          [&] {
            return hosq::detail::encode_error(writer,
                                              ErrorCode::duplicate_member,
                                              "typed mapping has duplicate key");
          });
      return;
    }
    if (!hosq::detail::encode_token(writer, TokenType::ObjectBegin)) return;
    for (std::size_t i = 0; i < value.size(); ++i) {
      const auto& [key, item] = value.entries()[i];
      if (!hosq::detail::encode_mapping_member(
              writer, i,
              [&] {
                return hosq::detail::encoded_key_segment<
                    K, std::remove_cvref_t<decltype(writer)>>(key, i);
              },
              [&] {
                return hosq::detail::encode_container_element<K>(key, writer);
              },
              [&] {
                return hosq::detail::encode_container_element<V>(item, writer);
              }))
        return;
    }
    (void)hosq::detail::encode_token(writer, TokenType::ObjectEnd);
  }
};

template <hosq::detail::ElemT E>
struct TypedOptionalImpl {
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const std::optional<typename E::storage_type>& value,
                  Context& ctx) const -> void {
    if (!value) {
      (void)hosq::detail::encode_error(
          ctx.writer(), ErrorCode::invalid_object_state,
          "empty optional is missing and has no value to encode");
      return;
    }
    (void)hosq::detail::encode_container_element<E>(*value, ctx.writer());
  }
};

}  // namespace hosq::encode::detail
