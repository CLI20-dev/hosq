#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <ranges>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/detail/type_traits.hh"
#include "hosq/mapping_value.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/detail/typed_value.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/scalar_codec.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::decode::detail {

template <hosq::detail::ElemT E>
struct TypedArrayImpl;
template <hosq::detail::ElemT K, hosq::detail::ElemT V>
struct TypedMappingImpl;
template <hosq::detail::ElemT E>
struct TypedOptionalImpl;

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

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <class T>
struct IsContainerTuple : std::false_type {};

template <class... T>
struct IsContainerTuple<std::tuple<T...>> : std::true_type {};

template <class T>
auto container_tuple(T& value) {
  if constexpr (IsContainerTuple<std::remove_cvref_t<T>>::value)
    return std::apply([](auto&... field) -> auto { return std::tie(field...); },
                      value);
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

// Semantic equality for typed mapping keys. Objects compare by member rather
// than input order; nested arrays and aggregates need no user-defined
// operator==.
template <class T>
auto container_equal(const T& a, const T& b) -> bool {
  using U = std::remove_cvref_t<T>;
  if constexpr (ElemT<U>) {
    return container_equal(a.value(), b.value());
  } else if constexpr (EntryT<U>) {
    return container_equal(*a, *b);
  } else if constexpr (::hosq::detail::is_specialization_v<U, std::optional>) {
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
  } else if constexpr (::hosq::detail::is_specialization_v<U, Map>) {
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
    return std::ranges::equal(a, b, [](const auto& x, const auto& y) -> auto {
      return container_equal(x, y);
    });
  } else if constexpr (requires {
                         { a == b } -> std::convertible_to<bool>;
                       }) {
    return a == b;
  } else {
    const auto at = container_tuple(a);
    const auto bt = container_tuple(b);
    return [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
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
    const char* p = key.data();
    std::size_t n = key.size();
    std::uint64_t h = 0x9e3779b97f4a7c15ULL ^
                      (static_cast<std::uint64_t>(n) * 0xbf58476d1ce4e5b9ULL);
    while (n >= 8) {
      std::uint64_t w = 0;
      std::memcpy(&w, p, 8);
      h = (h ^ w) * 0x94d049bb133111ebULL;
      h ^= h >> 31;
      p += 8;
      n -= 8;
    }
    if (n > 0) {
      std::uint64_t w = 0;
      if (n >= 4) {
        std::uint32_t lo = 0;
        std::memcpy(&lo, p, 4);
        w = lo;
        p += 4;
        n -= 4;
        if (n >= 2) {
          std::uint16_t mid = 0;
          std::memcpy(&mid, p, 2);
          w |= static_cast<std::uint64_t>(mid) << 32;
          p += 2;
          n -= 2;
        }
        if (n == 1)
          w |= static_cast<std::uint64_t>(static_cast<unsigned char>(*p)) << 48;
      } else {
        if (n >= 2) {
          std::uint16_t lo = 0;
          std::memcpy(&lo, p, 2);
          w = lo;
          p += 2;
          n -= 2;
        }
        if (n == 1)
          w |= static_cast<std::uint64_t>(static_cast<unsigned char>(*p)) << 16;
      }
      h = (h ^ w) * 0xbf58476d1ce4e5b9ULL;
      h ^= h >> 31;
    }
    return static_cast<std::size_t>(h);
  } else {
    auto x = static_cast<std::uint64_t>(key);
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return static_cast<std::size_t>(x ^ (x >> 31));
  }
}

struct LazyScalarKeyIndex {
  static constexpr std::size_t kThreshold = 16;
  static constexpr std::size_t kInlineSize = 256;
  static constexpr std::size_t kInlineMaxEntries = 128;
  static constexpr std::uint16_t kInlineAbsent =
      std::numeric_limits<std::uint16_t>::max();
  static constexpr std::size_t kAbsent = std::numeric_limits<std::size_t>::max();

  enum class Mode : std::uint8_t { linear, inline_table, heap_table };

  struct ProbeResult {
    bool found = false;
    std::size_t slot = 0;
  };

  Mode mode = Mode::linear;
  std::array<std::uint16_t, kInlineSize> inline_buckets{};
  std::vector<std::size_t> buckets;

  template <class Key, class GetKey>
  auto probe(const Key& key, std::size_t count, GetKey& get_key) const
      -> ProbeResult {
    if (mode == Mode::linear) {
      for (std::size_t i = 0; i < count; ++i) {
        if (get_key(i) == key) return {.found = true, .slot = 0};
      }
      return {.found = false, .slot = 0};
    }
    if (mode == Mode::inline_table) {
      constexpr std::size_t mask = kInlineSize - 1;
      std::size_t slot = hash_scalar_key(key) & mask;
      while (true) {
        const std::uint16_t idx = inline_buckets[slot];
        if (idx == kInlineAbsent) return {.found = false, .slot = slot};
        if (get_key(idx) == key) return {.found = true, .slot = slot};
        slot = (slot + 1) & mask;
      }
    }
    const std::size_t mask = buckets.size() - 1;
    std::size_t slot = hash_scalar_key(key) & mask;
    while (true) {
      const std::size_t idx = buckets[slot];
      if (idx == kAbsent) return {.found = false, .slot = slot};
      if (get_key(idx) == key) return {.found = true, .slot = slot};
      slot = (slot + 1) & mask;
    }
  }

  template <class GetKey>
  void init_inline(std::size_t count, GetKey& get_key) {
    mode = Mode::inline_table;
    inline_buckets.fill(kInlineAbsent);
    constexpr std::size_t mask = kInlineSize - 1;
    for (std::size_t i = 0; i < count; ++i) {
      std::size_t slot = hash_scalar_key(get_key(i)) & mask;
      while (inline_buckets[slot] != kInlineAbsent) slot = (slot + 1) & mask;
      inline_buckets[slot] = static_cast<std::uint16_t>(i);
    }
  }

  template <class GetKey>
  void rebuild_heap(std::size_t count, std::size_t new_size, GetKey& get_key) {
    mode = Mode::heap_table;
    buckets.assign(new_size, kAbsent);
    const std::size_t mask = new_size - 1;
    for (std::size_t i = 0; i < count; ++i) {
      std::size_t slot = hash_scalar_key(get_key(i)) & mask;
      while (buckets[slot] != kAbsent) slot = (slot + 1) & mask;
      buckets[slot] = i;
    }
  }

  template <class GetKey>
  void init_from_existing(std::size_t count, GetKey& get_key) {
    if (count < kThreshold) {
      mode = Mode::linear;
    } else if (count < kInlineMaxEntries) {
      init_inline(count, get_key);
    } else {
      const std::size_t sz = std::bit_ceil(count * 2 + 2);
      rebuild_heap(count, sz, get_key);
    }
  }

  template <class GetKey>
  void on_insert(std::size_t new_idx, ProbeResult pr, GetKey& get_key) {
    const std::size_t new_count = new_idx + 1;
    if (mode == Mode::inline_table) {
      if (new_count > kInlineMaxEntries) {
        rebuild_heap(new_count, kInlineSize * 2, get_key);
      } else {
        inline_buckets[pr.slot] = static_cast<std::uint16_t>(new_idx);
      }
    } else if (mode == Mode::heap_table) {
      if (new_count * 2 > buckets.size()) {
        rebuild_heap(new_count, buckets.size() * 2, get_key);
      } else {
        buckets[pr.slot] = new_idx;
      }
    } else if (new_count >= kThreshold) {
      init_inline(new_count, get_key);
    }
  }
};

template <class Keys>
auto duplicate_key_index(const Keys& keys) -> std::optional<std::size_t> {
  using KeyT = std::remove_cvref_t<decltype(keys[0])>;
  const std::size_t n = keys.size();
  if (n <= 1) return std::nullopt;
  if constexpr (HashableScalarKeyT<KeyT>) {
    // Fast path: strictly ascending keys are guaranteed unique with zero
    // hashing and zero allocations.
    std::size_t i = 1;
    for (; i < n; ++i) {
      const auto& prev = keys[i - 1];
      const auto& cur = keys[i];
      if (!(prev < cur)) {
        if (prev == cur) return i;
        break;
      }
    }
    if (i == n) return std::nullopt;

    // Unsorted fallback: keys[0..i-1] are strictly ascending (unique).
    if (n <= LazyScalarKeyIndex::kThreshold) {
      for (std::size_t j = i; j < n; ++j) {
        const auto& cur = keys[j];
        for (std::size_t k = 0; k < j; ++k) {
          if (keys[k] == cur) return j;
        }
      }
      return std::nullopt;
    }
    if (n <= LazyScalarKeyIndex::kInlineMaxEntries) {
      const std::size_t table_size = std::bit_ceil(n * 2);
      const std::size_t mask = table_size - 1;
      std::array<std::uint16_t, LazyScalarKeyIndex::kInlineSize> table{};
      std::memset(table.data(), 0xff, table_size * sizeof(std::uint16_t));
      for (std::size_t k = 0; k < i; ++k) {
        std::size_t slot = hash_scalar_key(keys[k]) & mask;
        while (table[slot] != LazyScalarKeyIndex::kInlineAbsent)
          slot = (slot + 1) & mask;
        table[slot] = static_cast<std::uint16_t>(k);
      }
      for (std::size_t j = i; j < n; ++j) {
        const auto& cur = keys[j];
        std::size_t slot = hash_scalar_key(cur) & mask;
        while (true) {
          const std::uint16_t idx = table[slot];
          if (idx == LazyScalarKeyIndex::kInlineAbsent) {
            table[slot] = static_cast<std::uint16_t>(j);
            break;
          }
          if (keys[idx] == cur) return j;
          slot = (slot + 1) & mask;
        }
      }
      return std::nullopt;
    }
    const std::size_t table_size = std::bit_ceil(n * 2);
    const std::size_t mask = table_size - 1;
    std::vector<std::size_t> table(table_size, LazyScalarKeyIndex::kAbsent);
    for (std::size_t k = 0; k < i; ++k) {
      std::size_t slot = hash_scalar_key(keys[k]) & mask;
      while (table[slot] != LazyScalarKeyIndex::kAbsent)
        slot = (slot + 1) & mask;
      table[slot] = k;
    }
    for (std::size_t j = i; j < n; ++j) {
      const auto& cur = keys[j];
      std::size_t slot = hash_scalar_key(cur) & mask;
      while (true) {
        const std::size_t idx = table[slot];
        if (idx == LazyScalarKeyIndex::kAbsent) {
          table[slot] = j;
          break;
        }
        if (keys[idx] == cur) return j;
        slot = (slot + 1) & mask;
      }
    }
    return std::nullopt;
  } else {
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t j = 0; j < i; ++j)
        if (container_equal(keys[i], keys[j])) return i;
    return std::nullopt;
  }
}

}  // namespace hosq::detail

namespace hosq::decode::detail {

template <hosq::detail::ElemT E>
struct TypedArrayImpl {
  using storage_independent_step = TypedArrayImpl;
  using typed_producer = TypedArrayImpl;
  static_assert(hosq::detail::RequiredElemT<E>,
                "typed Array elements cannot be matching pipelines; use a "
                "variant candidate");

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
    if constexpr (::hosq::detail::use_fast_paths && requires {
                    ext::DecodeSemanticScalar<typename Context::reader_type>::
                        template try_read_typed_array<E>(reader, state, result);
                  }) {
      if (ext::DecodeSemanticScalar<typename Context::reader_type>::
              template try_read_typed_array<E>(reader, state, result))
        return result;
    }
    using Reader = typename Context::reader_type;
    using Item = typename E::storage_type;
    if constexpr (::hosq::detail::use_fast_paths && requires {
                    {
                      ext::DecodeArraySizeHint<Reader, Item>{}(state)
                    } -> std::same_as<std::size_t>;
                  }) {
      result.reserve(ext::DecodeArraySizeHint<Reader, Item>{}(state));
    }
    while (hosq::next_token<Expect::next_element_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ArrayEnd) break;
      if constexpr (hosq::detail::use_fast_paths &&
                    !std::same_as<typename E::storage_type, bool>) {
        auto& slot = result.emplace_back();
        hosq::detail::decode_storage<E>(slot, reader, state);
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
  using storage_independent_step = TypedMappingImpl;
  using typed_producer = TypedMappingImpl;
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
    if constexpr (::hosq::detail::use_fast_paths && requires {
                    ext::DecodeSemanticScalar<typename Context::reader_type>::
                        template try_read_typed_mapping<K, V>(reader, state,
                                                              result, key_index);
                  }) {
      if (ext::DecodeSemanticScalar<typename Context::reader_type>::
              template try_read_typed_mapping<K, V>(reader, state, result,
                                                    key_index))
        return result;
    }
    bool strictly_sorted = true;
    auto get_key = [&](std::size_t i) -> const auto& {
      return result.entries()[i].first;
    };
    while (hosq::next_token<Expect::next_member_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ObjectEnd) break;
      auto key = hosq::detail::decode_container_element<K>(reader, state);
      if (::hosq::detail::reader_error(reader, state)) break;
      hosq::detail::LazyScalarKeyIndex::ProbeResult probe_res{};
      if constexpr (hosq::detail::HashableScalarKeyT<typename K::storage_type>) {
        if (strictly_sorted) {
          if (!result.empty()) {
            const auto& last = result.entries().back().first;
            if (!(last < key)) {
              if (last == key)
                return hosq::detail::container_error<result_type>(
                    ctx, ErrorCode::duplicate_member,
                    "typed mapping has duplicate key");
              strictly_sorted = false;
              key_index.init_from_existing(result.size(), get_key);
              probe_res = key_index.probe(key, result.size(), get_key);
              if (probe_res.found)
                return hosq::detail::container_error<result_type>(
                    ctx, ErrorCode::duplicate_member,
                    "typed mapping has duplicate key");
            }
          }
        } else {
          probe_res = key_index.probe(key, result.size(), get_key);
          if (probe_res.found)
            return hosq::detail::container_error<result_type>(
                ctx, ErrorCode::duplicate_member,
                "typed mapping has duplicate key");
        }
      } else {
        for (const auto& entry : result) {
          if (hosq::detail::container_equal(entry.first, key))
            return hosq::detail::container_error<result_type>(
                ctx, ErrorCode::duplicate_member,
                "typed mapping has duplicate key");
        }
      }
      if (!hosq::next_token<Expect::member_value>(reader, state)) break;
      const std::size_t idx = result.size();
      if constexpr (hosq::detail::use_fast_paths &&
                    hosq::detail::standard_decoder<typename V::decoder_type>) {
        auto& entry = result.emplace_back(std::piecewise_construct,
                                          std::forward_as_tuple(std::move(key)),
                                          std::tuple<>{});
        hosq::detail::decode_storage<V>(entry.second, reader, state);
        if (::hosq::detail::reader_error(reader, state)) {
          result.entries().pop_back();
          break;
        }
      } else {
        auto value = hosq::detail::decode_container_element<V>(reader, state);
        if (::hosq::detail::reader_error(reader, state)) break;
        result.emplace_back(std::move(key), std::move(value));
      }
      if constexpr (hosq::detail::HashableScalarKeyT<typename K::storage_type>) {
        if (!strictly_sorted) key_index.on_insert(idx, probe_res, get_key);
      }
    }
    return result;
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
              writer, [&]() -> auto { return PathSegment::element(i); },
              [&]() -> auto {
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
          writer, [&]() -> auto { return PathSegment::key_at(*index); },
          [&]() -> auto {
            return hosq::detail::encode_error(writer,
                                              ErrorCode::duplicate_member,
                                              "typed mapping has duplicate key");
          });
      return;
    }
    if constexpr (::hosq::detail::use_fast_paths &&
                  std::same_as<typename K::storage_type, std::string> &&
                  std::same_as<typename V::storage_type, std::string> &&
                  std::same_as<typename K::encoder_type,
                               std::remove_cvref_t<decltype(encode::value)>> &&
                  std::same_as<typename V::encoder_type,
                               std::remove_cvref_t<decltype(encode::value)>> &&
                  requires {
                    ::hosq::writer_traits_t<std::remove_cvref_t<
                        decltype(writer)>>::try_write_string_mapping(writer,
                                                                     value);
                  }) {
      if (::hosq::writer_traits_t<std::remove_cvref_t<decltype(writer)>>::
              try_write_string_mapping(writer, value))
        return;
    }
    if (!hosq::detail::encode_token(writer, TokenType::ObjectBegin)) return;
    for (std::size_t i = 0; i < value.size(); ++i) {
      const auto& [key, item] = value.entries()[i];
      if (!hosq::detail::encode_mapping_member(
              writer, i,
              [&]() -> auto {
                return hosq::detail::encoded_key_segment<
                    K, std::remove_cvref_t<decltype(writer)>>(key, i);
              },
              [&]() -> auto {
                return hosq::detail::encode_container_element<K>(key, writer);
              },
              [&]() -> auto {
                return hosq::detail::encode_container_element<V>(item, writer);
              }))
        return;
    }
    (void)hosq::detail::encode_token(writer, TokenType::ObjectEnd);
  }
};

}  // namespace hosq::encode::detail
