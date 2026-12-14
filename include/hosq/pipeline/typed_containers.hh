#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/detail/document_storage.hh"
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
/// Preserve every pair supplied by the reader, including equal decoded keys.
template <hosq::detail::ElemT K, hosq::detail::ElemT V>
inline constexpr auto mapping = step<detail::TypedMappingImpl<K, V>>;
template <hosq::detail::ElemT E>
inline constexpr auto optional = step<detail::TypedOptionalImpl<E>>;

}  // namespace hosq::decode

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <class T, class Context>
auto container_error(Context& ctx, ErrorCode code, std::string_view detail)
    -> T {
  ::hosq::detail::report_reader_error(
      ctx.reader(), ctx.reader_state(),
      ::hosq::detail::ErrorInfo{
          code, ctx.reader().current_token(ctx.reader_state()).offset, detail});
  return T{};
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
    return read<std::vector<typename E::storage_type>, 0>(ctx);
  }

  template <class Result, std::size_t Reserve, class Context>
  static auto read(Context& ctx) -> Result {
    constexpr bool fixed = requires { typename std::tuple_size<Result>::type; };
    auto& reader = ctx.reader();
    auto& state = ctx.reader_state();
    Result result{};
    if (::hosq::detail::reader_error(reader, state)) return result;
    if (reader.current_token(state).type != TokenType::ArrayBegin)
      return hosq::detail::container_error<Result>(ctx, ErrorCode::type_mismatch,
                                                   "typed array expected array");
    if constexpr (!fixed) {
      if constexpr (Reserve != 0) result.reserve(Reserve);
      if constexpr (std::same_as<Result,
                                 std::vector<typename E::storage_type>> &&
                    ::hosq::detail::use_fast_paths && requires {
                      ext::DecodeSemanticScalar<typename Context::reader_type>::
                          template try_read_typed_array<E>(reader, state,
                                                           result);
                    }) {
        if (ext::DecodeSemanticScalar<typename Context::reader_type>::
                template try_read_typed_array<E>(reader, state, result)) {
          // A backend may have replaced the vector with its own buffer.
          if constexpr (Reserve != 0) result.reserve(Reserve);
          return result;
        }
      }
      using Reader = typename Context::reader_type;
      using Item = typename E::storage_type;
      if constexpr (Reserve == 0 && std::same_as<Result, std::vector<Item>> &&
                    ::hosq::detail::use_fast_paths && requires {
                      {
                        ext::DecodeArraySizeHint<Reader, Item>{}(state)
                      } -> std::same_as<std::size_t>;
                    }) {
        result.reserve(ext::DecodeArraySizeHint<Reader, Item>{}(state));
      }
    }
    [[maybe_unused]] std::size_t index = 0;
    while (hosq::next_token<Expect::next_element_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ArrayEnd) {
        if constexpr (fixed) {
          if (index != result.size())
            return hosq::detail::container_error<Result>(
                ctx, ErrorCode::size_mismatch, "too few array elements");
        }
        break;
      }
      if constexpr (fixed) {
        if (index == result.size())
          return hosq::detail::container_error<Result>(
              ctx, ErrorCode::size_mismatch, "too many array elements");
        hosq::detail::decode_storage<E>(result[index++], reader, state);
        if (::hosq::detail::reader_error(reader, state)) break;
      } else if constexpr (hosq::detail::use_fast_paths &&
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

template <hosq::detail::ElemT E>
struct SpanImpl {
  using storage_independent_step = SpanImpl;
  using typed_producer = SpanImpl;
  using Result = std::span<const typename E::storage_type>;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> Result {
    auto* storage = ::hosq::detail::document_storage(ctx.reader_state());
    if (!storage)
      return hosq::detail::container_error<Result>(
          ctx, ErrorCode::invalid_state,
          "Array requires Document (use Vector for standalone decoding)");
    auto values = TypedArrayImpl<E>{}(ctx);
    if (::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()))
      return {};
    return storage->keep(std::move(values));
  }
};

template <hosq::detail::ElemT E, class Result, std::size_t Reserve>
struct ConfiguredArrayImpl : TypedArrayImpl<E> {
  using storage_independent_step = ConfiguredArrayImpl;
  using typed_producer = ConfiguredArrayImpl;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> Result {
    return TypedArrayImpl<E>::template read<Result, Reserve>(ctx);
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
    if constexpr (::hosq::detail::use_fast_paths && requires {
                    ext::DecodeSemanticScalar<typename Context::reader_type>::
                        template try_read_typed_mapping<K, V>(reader, state,
                                                              result);
                  }) {
      if (ext::DecodeSemanticScalar<typename Context::reader_type>::
              template try_read_typed_mapping<K, V>(reader, state, result))
        return result;
    }
    while (hosq::next_token<Expect::next_member_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ObjectEnd) break;
      auto key = hosq::detail::decode_container_element<K>(reader, state);
      if (::hosq::detail::reader_error(reader, state)) break;
      if (!hosq::next_token<Expect::member_value>(reader, state)) break;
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
  auto operator()(const auto& value, Context& ctx) const -> void {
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

template <hosq::detail::ElemT E>
struct ConfiguredArrayImpl : TypedArrayImpl<E> {};

template <hosq::detail::ElemT K, hosq::detail::ElemT V>
struct TypedMappingImpl {
  using value_type =
      MappingValue<typename K::storage_type, typename V::storage_type>;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const value_type& value, Context& ctx) const -> void {
    auto& writer = ctx.writer();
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
