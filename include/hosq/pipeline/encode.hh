#pragma once

#include <array>
#include <cassert>
#include <charconv>
#include <concepts>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "hosq/detail/native_encode.hh"
#include "hosq/pipeline.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::encode {

namespace detail {

template <class T>
concept OptionalT =
    ::hosq::detail::is_specialization_v<std::remove_cvref_t<T>, std::optional>;

using ::hosq::detail::Number;

template <Number T>
struct NumberImpl;

struct BooleanImpl {
  auto operator()(bool value) const -> std::string_view;

  auto operator()(const std::optional<bool>& value) const -> std::string_view;
};

struct StringViewImpl {
  auto operator()(std::string_view sv) const -> std::string_view;

  auto operator()(const std::optional<std::string_view>& value) const
      -> std::string_view;
};

struct IdentityImpl {
  template <class T>
  auto operator()(T value) const -> T;
};

// Terminal semantic encoding: storage and traversal stay format-independent.
struct ValueImpl {
  template <class T, class Context>
  auto operator()(const T& input, Context& ctx) const -> void;
};

}  // namespace detail

/// Writes a semantic value through the concrete writer. Supports scalar,
/// optional/variant, range, Map and schema storage; empty optionals are errors.
inline constexpr auto value = step<detail::ValueImpl>;

/// Encodes arithmetic values as JSON number text.
template <detail::Number T>
inline constexpr auto number = step<detail::NumberImpl<T>>;

/// Encodes bool as "true" or "false".
inline constexpr auto boolean = step<detail::BooleanImpl>;

/// Passes an already encoded string representation through unchanged.
inline constexpr auto string_view = step<detail::StringViewImpl>;

/// Passes any value through unchanged.
inline constexpr auto identity = step<detail::IdentityImpl>;

}  // namespace hosq::encode

namespace hosq::detail {

// A custom key pipeline can transform private storage before emitting a key.
// Only the unmodified semantic encoder identifies its text by storage.
template <class E, class W>
auto encoded_key_segment(const typename E::storage_type& key,
                         std::size_t ordinal) -> PathSegment;

}  // namespace hosq::detail

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::encode::detail {

template <Number T>
struct NumberImpl {
  auto operator()(T value) const -> std::string {
    // std::to_chars for integral and floating-point types writes into a
    // caller-provided contiguous character buffer.
    std::array<char, 128> buffer{};

    const auto result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);

    assert(result.ec == std::errc{});

    return std::string{buffer.data(), result.ptr};
  }

  template <class U>
    requires(OptionalT<U> &&
             std::same_as<typename std::remove_cvref_t<U>::value_type, T>)
  auto operator()(U&& value) const -> std::string {
    assert(value.has_value());
    return (*this)(*std::forward<U>(value));
  }
};

inline auto BooleanImpl::operator()(bool value) const -> std::string_view {
  return value ? std::string_view{"true"} : std::string_view{"false"};
}

inline auto BooleanImpl::operator()(const std::optional<bool>& value) const
    -> std::string_view {
  assert(value.has_value());
  return (*this)(*value);
}

inline auto StringViewImpl::operator()(std::string_view sv) const
    -> std::string_view {
  return sv;
}

inline auto StringViewImpl::operator()(
    const std::optional<std::string_view>& value) const -> std::string_view {
  assert(value.has_value());
  return *value;
}

template <class T>
auto IdentityImpl::operator()(T value) const -> T {
  return value;
}

template <class T, class Context>
auto ValueImpl::operator()(const T& input, Context& ctx) const -> void {
  using W = std::remove_cvref_t<decltype(ctx.writer())>;
  if (!ext::EncodeValue<W>{}(input, ctx.writer()) &&
      ::hosq::detail::writer_error(ctx.writer()).is_ok())
    (void)hosq::detail::encode_error(
        ctx.writer(), ErrorCode::write_failed,
        "EncodeValue returned false without reporting an error");
}

}  // namespace hosq::encode::detail

namespace hosq::detail {

template <class E, class W>
auto encoded_key_segment(const typename E::storage_type& key,
                         std::size_t ordinal) -> PathSegment {
  using Adapter = ext::EncodeValue<W>;
  if constexpr (std::same_as<typename E::encoder_type,
                             std::remove_cvref_t<decltype(encode::value)>> &&
                requires {
                  typename Adapter::native_encoder;
                  requires std::same_as<typename Adapter::native_encoder,
                                        Adapter>;
                })
    return mapping_key_segment(key, ordinal);
  else
    return PathSegment::key_at(ordinal);
}

}  // namespace hosq::detail
