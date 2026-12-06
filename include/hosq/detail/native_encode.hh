#pragma once

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "hosq/detail/byte_data.hh"
#include "hosq/bytes_view.hh"
#include "hosq/detail/compiler.hh"
#include "hosq/detail/decimal_fraction.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/detail/utf8.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/fwd.hh"
#include "hosq/map.hh"
#include "hosq/mapping_value.hh"
#include "hosq/string_literal.hh"
#include "hosq/value_types.hh"
#include "hosq/writer_base.hh"

namespace hosq::detail {

template <class T>
struct IsEncodeOptional : std::false_type {};

template <class T>
struct IsEncodeOptional<std::optional<T>> : std::true_type {};

template <class T>
struct IsEncodeVariant : std::false_type {};

template <class... T>
struct IsEncodeVariant<std::variant<T...>> : std::true_type {};

template <class T>
struct IsEncodeMap : std::false_type {};

template <class K, class V>
struct IsEncodeMap<Map<K, V>> : std::true_type {};

template <class W>
auto encode_error(W& writer, ErrorCode code, std::string_view why) -> bool {
  report_writer_error(writer, {code, writer.output().size(), why});
  return false;
}

template <class W>
auto encode_token(W& writer, TokenType type) -> bool {
  (void)writer.write({0, type, 0});
  return ::hosq::detail::writer_error(writer).is_ok();
}

// Legacy JSON writers accept encoded bytes through WriteRequest. This fallback
// leaves encode::number/boolean/string_view and custom pipelines unchanged.
template <class W>
auto encode_json_scalar(W& writer, std::string_view value, bool string) -> bool {
  const auto buffer = writer.write(
      {value.size(), TokenType::Scalar,
       static_cast<std::uint8_t>(string ? JsonTokenContext::string
                                        : JsonTokenContext::literal)});
  if (::hosq::detail::writer_error(writer)) return false;
  if (!value.empty()) std::memcpy(buffer.data(), value.data(), value.size());
  return writer.commit(value.size());
}

// A formatted literal is backed by the conversion buffer or a string literal.
template <class W>
auto encode_json_literal(W& writer, std::string_view text) -> bool {
  if constexpr (requires { writer_traits_t<W>::write_literal(writer, text); })
    return writer_traits_t<W>::write_literal(writer, text);
  else
    return encode_json_scalar(writer, text, false);
}

inline auto escaped_string_body(std::string_view value) -> std::string {
  static constexpr std::string_view hex = "0123456789abcdef";
  std::string out;
  out.reserve(value.size());
  for (unsigned char c : value) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20 || c == 0x7f) {
          out += "\\u00";
          out.push_back(hex[c >> 4]);
          out.push_back(hex[c & 0x0f]);
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

// The caller reserves two extra characters after last for the real suffix.
inline auto format_json_real(char* first, char* last, double value)
    -> std::to_chars_result {
  const bool whole = std::trunc(value) == value;
  if (whole && std::abs(value) < 0x1p53) {
    const auto magnitude = static_cast<std::uint64_t>(std::abs(value));
    // Up to four digits, or with no trailing zero, fixed decimal is always
    // shorter than scientific notation. Preserve to_chars' choice elsewhere.
    if (magnitude < 10000 || magnitude % 10 != 0) {
      if (std::signbit(value)) *first++ = '-';
      auto result = std::to_chars(first, last, magnitude);
      if (result.ec == std::errc{}) {
        *result.ptr++ = '.';
        *result.ptr++ = '0';
      }
      return result;
    }
  }
  if (!whole) {
    if (char* end = json::compact_detail::try_write_fraction(first, last, value))
      return {.ptr = end, .ec = {}};
  }
  auto result = std::to_chars(first, last, value);
  if (result.ec == std::errc{} && whole) {
    const std::string_view text(first, result.ptr - first);
    if (text.find_first_of(".eE") == text.npos) {
      *result.ptr++ = '.';
      *result.ptr++ = '0';
    }
  }
  return result;
}

template <class T, class W>
HOSQ_ALWAYS_INLINE auto encode_native_value(const T& value, W& writer) -> bool {
  using V = std::remove_cvref_t<T>;
  if (::hosq::detail::writer_error(writer)) return false;
  if constexpr (IsEncodeOptional<V>::value) {
    if (!value)
      return encode_error(
          writer, ErrorCode::invalid_object_state,
          "empty optional is not an encoded value; use nullptr for null");
    return encode_native_value(*value, writer);
  } else if constexpr (IsEncodeVariant<V>::value) {
    if (value.valueless_by_exception())
      return encode_error(writer, ErrorCode::invalid_object_state,
                          "valueless variant cannot be encoded");
    return std::visit(
        [&](const auto& item) -> auto {
          return encode_native_value(item, writer);
        },
        value);
  } else if constexpr (std::same_as<V, std::nullptr_t>) {
    if constexpr (requires { writer.write_null(); })
      return writer.write_null();
    else if constexpr (writer_traits_t<W>::format == Format::json)
      return encode_json_literal(writer, "null");
  } else if constexpr (std::same_as<V, bool>) {
    if constexpr (requires { writer.write_boolean(value); })
      return writer.write_boolean(value);
    else if constexpr (writer_traits_t<W>::format == Format::json)
      return encode_json_literal(writer, value ? "true" : "false");
  } else if constexpr (is_extended_value<V>) {
    if constexpr (requires { writer.write_semantic(value); })
      return writer.write_semantic(value);
    return encode_error(writer, ErrorCode::unsupported_type,
                        "this format has no codec for this semantic type");
  } else if constexpr (std::same_as<V, BytesValue>) {
    const BytesView bytes(
        ::hosq::detail::byte_data(value.value.data()),
        value.value.size());
    if constexpr (requires { writer.write_binary(bytes, value.subtype); })
      return writer.write_binary(bytes, value.subtype);
    else if constexpr (requires { writer.write_binary(bytes); }) {
      if (value.subtype != 0)
        return encode_error(writer, ErrorCode::unsupported_type,
                            "writer cannot represent BSON binary subtype");
      return writer.write_binary(bytes);
    }
  } else if constexpr (std::integral<V> || std::floating_point<V>) {
    if constexpr (requires { writer.write_number(value); })
      return writer.write_number(value);
    else if constexpr (writer_traits_t<W>::format == Format::json) {
      if constexpr (std::floating_point<V>) {
        if (!std::isfinite(value))
          return encode_error(writer, ErrorCode::unsupported_type,
                              "JSON has no non-finite numbers");
        if (value < -std::numeric_limits<double>::max() ||
            value > std::numeric_limits<double>::max())
          return encode_error(writer, ErrorCode::out_of_range,
                              "floating value exceeds binary64 range");
        if constexpr (std::numeric_limits<V>::digits >
                      std::numeric_limits<double>::digits)
          if (static_cast<V>(static_cast<double>(value)) != value)
            return encode_error(
                writer, ErrorCode::out_of_range,
                "floating value is not representable as binary64");
      }
      // Leave room for the real-number suffix when to_chars emits an integer.
      std::array<char, 130> buffer{};
      const auto result = [&]() -> auto {
        // Common floating schemas decode JSON's numeric value as binary64.
        // Promote float before formatting to retain its exact value there.
        if constexpr (std::floating_point<V>)
          return format_json_real(buffer.data(),
                                  buffer.data() + buffer.size() - 2,
                                  static_cast<double>(value));
        else
          return std::to_chars(buffer.data(), buffer.data() + buffer.size() - 2,
                               value);
      }();
      if (result.ec != std::errc{})
        return encode_error(writer, ErrorCode::conversion_error,
                            "cannot format number");
      return encode_json_literal(
          writer,
          {buffer.data(), static_cast<std::size_t>(result.ptr - buffer.data())});
    }
  } else if constexpr (std::convertible_to<const T&, std::string_view>) {
    if constexpr (std::is_pointer_v<V>)
      if (!value)
        return encode_error(writer, ErrorCode::invalid_object_state,
                            "null C string; use nullptr for a null value");
    const std::string_view text = value;
    if constexpr (requires { writer.write_string(text); })
      return writer.write_string(text);
    else if constexpr (requires {
                         writer_traits_t<W>::write_string(writer, text);
                       })
      return writer_traits_t<W>::write_string(writer, text);
    else if constexpr (writer_traits_t<W>::format == Format::json) {
      if (invalid_utf8_offset(text) != text.size())
        return encode_error(writer, ErrorCode::invalid_utf8,
                            "string must be valid UTF-8");
      const auto escaped = escaped_string_body(text);
      return encode_json_scalar(writer, escaped, true);
    }
  } else if constexpr (std::same_as<V, BytesView>) {
    if constexpr (requires { writer.write_binary(value); })
      return writer.write_binary(value);
  } else if constexpr (IsMappingValue<V>::value) {
    if (!encode_token(writer, TokenType::ObjectBegin)) return false;
    std::size_t ordinal = 0;
    for (const auto& [key, item] : value.entries()) {
      if (!encode_mapping_member(
              writer, ordinal,
              [&]() -> auto { return mapping_key_segment(key, ordinal); },
              [&]() -> auto { return encode_native_value(key, writer); },
              [&]() -> auto { return encode_native_value(item, writer); }))
        return false;
      ++ordinal;
    }
    return encode_token(writer, TokenType::ObjectEnd);
  } else if constexpr (IsEncodeMap<V>::value) {
    if constexpr (std::ranges::sized_range<decltype(value.keys())> &&
                  std::ranges::sized_range<decltype(value.values())>) {
      if (std::ranges::size(value.keys()) != std::ranges::size(value.values()))
        return encode_error(writer, ErrorCode::size_mismatch,
                            "map key/value lengths differ");
      if (!encode_token(writer, TokenType::ObjectBegin)) return false;
      auto key = std::ranges::begin(value.keys());
      auto item = std::ranges::begin(value.values());
      for (std::size_t ordinal = 0; key != std::ranges::end(value.keys());
           ++key, ++item, ++ordinal) {
        const auto& name = *key;
        if (!encode_mapping_member(
                writer, ordinal,
                [&]() -> auto { return mapping_key_segment(name, ordinal); },
                [&]() -> auto { return encode_native_value(name, writer); },
                [&]() -> auto { return encode_native_value(*item, writer); }))
          return false;
      }
      return encode_token(writer, TokenType::ObjectEnd);
    } else
      return encode_error(writer, ErrorCode::unsupported_type,
                          "map encoding requires range key/value storages");
  } else if constexpr (ElemT<V> || AsEntryTupleT<V> || AsNamedEntryTupleT<V> ||
                       AsTryEntryTupleT<V> || AsElemTupleT<V> ||
                       AsTryElemTupleT<V>) {
    return Encoder<W>::encode_to_writer(value, writer);
  } else if constexpr (std::ranges::input_range<const V>) {
    if (!encode_token(writer, TokenType::ArrayBegin)) return false;
    std::size_t index = 0;
    for (const auto& item : value) {
      if (!encode_at(
              writer, [&]() -> auto { return PathSegment::element(index); },
              [&]() -> auto { return encode_native_value(item, writer); }))
        return false;
      ++index;
    }
    return encode_token(writer, TokenType::ArrayEnd);
  }
  return encode_error(writer, ErrorCode::unsupported_type,
                      "no encoding for this value type or writer");
}

}  // namespace hosq::detail

namespace hosq::ext {

// Writer-specific value conversion is an optional extension, mirroring the
// reader's scalar conversion extensions without changing WriterConcept.
template <WriterConcept W>
struct EncodeValue {
  using native_adapter = EncodeValue;
  using native_encoder = EncodeValue;

  template <StringLiteral Name>
    requires requires(W& w) { writer_traits_t<W>::template write_key<Name>(w); }
  auto key(W& writer) const -> bool {
    return writer_traits_t<W>::template write_key<Name>(writer);
  }

  template <class T>
  auto operator()(const T& value, W& writer) const -> bool {
    return detail::encode_native_value(value, writer);
  }
};

}  // namespace hosq::ext
