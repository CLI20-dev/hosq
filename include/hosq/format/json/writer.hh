#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/detail/conversion/decimal/digits.hh"
#include "hosq/detail/conversion/decimal/integer.hh"
#include "hosq/detail/conversion/decimal/real.hh"
#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/detail/native_encode.hh"
#include "hosq/detail/record_reserve.hh"
#include "hosq/error.hh"
#include "hosq/format/json/detail/compact_encode.hh"
#include "hosq/format/json/detail/token_writer.hh"
#include "hosq/reader_base.hh"
#include "hosq/string_literal.hh"
#include "hosq/writer_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

namespace json {

template <std::size_t MaxDepth = 1024>
class CompactWriter : public detail::TokenWriter<MaxDepth> {
  using Base = detail::TokenWriter<MaxDepth>;

 public:
  explicit CompactWriter(std::string& output) noexcept;

 private:
  friend struct ::hosq::WriterTraits<CompactWriter>;

  using Base::after_value;
  using Base::depth_;
  using Base::error_;
  using Base::fail_bool;
  using Base::finish_scalar;
  using Base::finished_;
  using Base::frame;
  using Base::output_;
  using Base::pending_;
  using Base::root_written_;
  using Base::start_scalar;
  using typename Base::FrameKind;

  template <class Fill>
  void resize_output(std::size_t bound, Fill fill);

  // Keys, punctuation and scalar bounds are known from the schema. Reserve
  // those once per row. Only variable-length string bodies spend extra room.
  template <class T>
  static consteval auto record_value_bound() -> std::size_t;

  template <class Field>
  static consteval auto record_field_bound() -> std::size_t;

  template <class T>
  static auto append_record_value(char* cur, std::size_t& extra, const T& value)
      -> char*;

  template <std::integral T>
  static auto write_record_integer(char* cur, T value) -> char*;

  template <class T>
  static auto append_record_numbers(char* cur, std::size_t& extra,
                                    const T& value) -> char*;

  template <class Field>
  static auto append_record_field(char* cur, std::size_t& extra,
                                  const Field& field) -> char*;

  template <class Row>
  static auto append_record_row(char* cur, std::size_t extra, const Row& row,
                                bool comma) -> char*;

  template <class Row>
  void write_records(std::span<const Row> rows);

  template <compact_detail::CompactNumber T>
  auto write_numbers(std::span<const T> values) -> void;

  auto append_literal(std::string_view text) -> bool;

  template <StringLiteral Name>
  auto write_named_key() -> bool;

  // Semantic strings bypass the writable-buffer protocol. Validate before
  // emitting punctuation so a failed write preserves the diagnostic offset.
  [[nodiscard]] auto write_semantic_string(std::string_view text) -> bool;

  auto append_string(std::string_view text, std::size_t plain) -> bool;
};

static_assert(WriterConcept<CompactWriter<>>);

// JSON output is compact by default.
template <std::size_t MaxDepth = 1024>
using Writer = CompactWriter<MaxDepth>;

}  // namespace json

namespace detail {

template <std::size_t MaxDepth>
struct WriterErrorAccess<json::CompactWriter<MaxDepth>>
    : WriterErrorAccess<json::detail::TokenWriter<MaxDepth>> {};

}  // namespace detail

template <std::size_t MaxDepth>
struct WriterTraits<json::CompactWriter<MaxDepth>> {
  using compact_writer = json::CompactWriter<MaxDepth>;

  template <class Row>
  static auto contains_output(const json::CompactWriter<MaxDepth>& writer,
                              std::span<const Row> rows) -> bool;

  template <class Row>
  static void write_records(compact_writer& writer, std::span<const Row> rows);

  template <json::compact_detail::CompactNumber T>
  static auto write_numbers(json::CompactWriter<MaxDepth>& writer,
                            std::span<const T> values) -> void;

  template <StringLiteral Name, std::same_as<json::CompactWriter<MaxDepth>> W>
  static auto write_key(W& writer) -> bool;

  template <std::same_as<json::CompactWriter<MaxDepth>> W>
  static auto write_string(W& writer, std::string_view text) -> bool;

  template <std::same_as<json::CompactWriter<MaxDepth>> W>
  static auto write_literal(W& writer, std::string_view formatted) -> bool;

  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::json {

template <std::size_t MaxDepth>
inline CompactWriter<MaxDepth>::CompactWriter(std::string& output) noexcept
    : Base(output) {}

template <std::size_t MaxDepth>
template <class Fill>
void CompactWriter<MaxDepth>::resize_output(std::size_t bound, Fill fill) {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  output_.resize_and_overwrite(bound, fill);
#else
  output_.resize(bound);
  output_.resize(fill(output_.data(), bound));
#endif
}

template <std::size_t MaxDepth>
template <class T>
consteval auto CompactWriter<MaxDepth>::record_value_bound() -> std::size_t {
  if constexpr (::hosq::detail::is_specialization_v<T, std::optional>)
    return record_value_bound<typename T::value_type>();
  else if constexpr (std::same_as<T, std::string>)
    return 2;
  else if constexpr (std::same_as<T, bool>)
    return 5;
  else if constexpr (compact_detail::CompactNumber<T> && std::integral<T>)
    return std::numeric_limits<T>::digits10 + 3;
  else if constexpr (compact_detail::CompactNumber<T>)
    return 31;
  else
    return 0;
}

template <std::size_t MaxDepth>
template <class Field>
consteval auto CompactWriter<MaxDepth>::record_field_bound() -> std::size_t {
  using F = std::remove_cvref_t<Field>;
  constexpr auto value =
      compact_detail::RecordNumbers<
          CompactWriter, typename F::value_type::encoder_type, true>::value
          ? 2
          : record_value_bound<typename F::value_type::storage_type>();
  constexpr auto name = F::key_literal.view();
  if constexpr (value == 0 ||
                ::hosq::detail::string_codec::copyable_prefix<false>(name) !=
                    name.size())
    return 0;
  return name.size() + 4 + value;
}

template <std::size_t MaxDepth>
template <class T>
auto CompactWriter<MaxDepth>::append_record_value(char* cur, std::size_t& extra,
                                                  const T& value) -> char* {
  if constexpr (::hosq::detail::is_specialization_v<T, std::optional>) {
    return value ? append_record_value(cur, extra, *value) : nullptr;
  } else if constexpr (std::same_as<T, std::string>) {
    if (value.size() > extra) return nullptr;
    *cur++ = '"';
    const auto plain =
        ::hosq::detail::string_codec::copy_record_prefix(cur, value);
    cur += plain;
    extra -= plain;
    if (plain != value.size()) {
      const auto tail =
          std::string_view(value.data() + plain, value.size() - plain);
      char* next = ::hosq::detail::string_codec::copy_record_escaped_tail(
          cur, tail, extra);
      if (!next) return nullptr;
      extra -= static_cast<std::size_t>(next - cur);
      cur = next;
    }
    *cur++ = '"';
  } else if constexpr (std::same_as<T, bool>) {
    cur = value ? std::copy_n("true", 4, cur) : std::copy_n("false", 5, cur);
  } else if constexpr (compact_detail::CompactNumber<T>) {
    if constexpr (std::floating_point<T>) {
      if (!std::isfinite(value)) return nullptr;
      cur = ::hosq::detail::format_real(cur, cur + 29, value).ptr;
    } else {
      cur = std::to_chars(cur, cur + record_value_bound<T>(), value).ptr;
    }
  } else {
    return nullptr;
  }
  return cur;
}

template <std::size_t MaxDepth>
template <std::integral T>
auto CompactWriter<MaxDepth>::write_record_integer(char* cur, T value) -> char* {
  using Unsigned = std::make_unsigned_t<T>;
  bool negative = false;
  if constexpr (std::signed_integral<T>) negative = value < 0;
  const auto raw = static_cast<Unsigned>(value);
  const auto magnitude = negative ? static_cast<Unsigned>(0 - raw) : raw;
  if (magnitude < 10000) {
    if (negative) *cur++ = '-';
    auto digits = static_cast<unsigned>(magnitude);
    const auto* pairs = ::hosq::detail::decimal_digit_pairs.data();
    if (digits >= 100) {
      const auto high = digits / 100;
      const auto one = static_cast<unsigned>(high < 10);
      // With a single leading digit the next pair overwrites the spare
      // byte. The caller has already reserved a full integer-width slot.
      std::memcpy(cur, pairs + high * std::size_t{2} + one, 2);
      cur += 2 - one;
      digits %= 100;
    } else if (digits < 10) {
      *cur++ = static_cast<char>('0' + digits);
      return cur;
    }
    std::memcpy(cur, pairs + digits * std::size_t{2}, 2);
    return cur + 2;
  }
  if constexpr (sizeof(T) == 4 || sizeof(T) == 8)
    return ::hosq::detail::decimal_integer::write(cur, value);
  return std::to_chars(cur, cur + record_value_bound<T>(), value).ptr;
}

template <std::size_t MaxDepth>
template <class T>
auto CompactWriter<MaxDepth>::append_record_numbers(char* cur,
                                                    std::size_t& extra,
                                                    const T& value) -> char* {
  if constexpr (::hosq::detail::is_specialization_v<T, std::optional>) {
    return value ? append_record_numbers(cur, extra, *value) : nullptr;
  } else {
    constexpr auto width = record_value_bound<typename T::value_type>() + 1;
    using Number = typename T::value_type;
    if constexpr (std::floating_point<Number>) {
      if (value.size() > extra / width) return nullptr;
      *cur++ = '[';
      const char* const begin = cur;
      for (const Number item : value) {
        if (!std::isfinite(item)) [[unlikely]]
          return nullptr;
        cur = ::hosq::detail::format_real(cur, cur + 29, item).ptr;
        *cur++ = ',';
      }
      if (cur != begin) --cur;
      extra -= static_cast<std::size_t>(cur - begin);
      *cur++ = ']';
    } else if constexpr (sizeof(Number) <= 4) {
      const auto size = value.size();
      if (size > extra / width) return nullptr;
      auto* next = cur;
      *next++ = '[';
      const auto* const begin = next;
      if (size != 0) {
        const auto* item = value.data();
        const auto* const end = item + size;
        while (item != end) {
          next = write_record_integer(next, *item++);
          // The per-element bound also covers this last temporary comma.
          *next++ = ',';
        }
        --next;
      }
      extra -= static_cast<std::size_t>(next - begin);
      *next++ = ']';
      cur = next;
    } else {
      if (value.size() > extra / width) return nullptr;
      *cur++ = '[';
      const char* const begin = cur;
      bool comma = false;
      for (auto item : value) {
        if (comma) *cur++ = ',';
        cur = write_record_integer(cur, item);
        comma = true;
      }
      extra -= static_cast<std::size_t>(cur - begin);
      *cur++ = ']';
    }
    return cur;
  }
}

template <std::size_t MaxDepth>
template <class Field>
auto CompactWriter<MaxDepth>::append_record_field(char* cur, std::size_t& extra,
                                                  const Field& field) -> char* {
  using F = std::remove_cvref_t<Field>;
  static constexpr auto name = F::key_literal;
  if constexpr (::hosq::detail::IsOmitAbsentField<F>::value) {
    if (!(*field).has_value()) return cur;
  }
  *cur++ = '"';
  cur = std::copy_n(name.data(), name.size(), cur);
  *cur++ = '"';
  *cur++ = ':';
  if constexpr (compact_detail::RecordNumbers<
                    CompactWriter, typename F::value_type::encoder_type,
                    true>::value) {
    cur = append_record_numbers(cur, extra, *field);
  } else {
    cur = append_record_value(cur, extra, *field);
  }
  if (!cur) return nullptr;
  *cur++ = ',';
  return cur;
}

template <std::size_t MaxDepth>
template <class Row>
auto CompactWriter<MaxDepth>::append_record_row(char* cur, std::size_t extra,
                                                const Row& row, bool comma)
    -> char* {
  if (comma) *cur++ = ',';
  *cur++ = '{';
  const char* const first_key = cur;
  if (!std::apply(
          [&](const auto&... field) -> auto {
            auto append = [&](const auto& item) HOSQ_ALWAYS_INLINE_ATTR -> bool {
              cur = append_record_field(cur, extra, item);
              return cur != nullptr;
            };
            return (append(field) && ...);
          },
          ::hosq::detail::as_tuple(row)))
    return nullptr;
  if (cur == first_key)
    *cur++ = '}';
  else
    cur[-1] = '}';
  return cur;
}

template <std::size_t MaxDepth>
template <class Row>
void CompactWriter<MaxDepth>::write_records(std::span<const Row> rows) {
  using Fields = decltype(::hosq::detail::as_tuple(rows.front()));
  constexpr auto fixed =
      []<class... F>(std::type_identity<std::tuple<F...>>) -> auto {
    if constexpr ((record_field_bound<std::remove_cvref_t<F>>() && ...))
      return (std::size_t{2} + ... +
              record_field_bound<std::remove_cvref_t<F>>());
    else
      return std::size_t{0};
  }(std::type_identity<Fields>{});
  constexpr auto extra_depth =
      []<class... F>(std::type_identity<std::tuple<F...>>) -> auto {
    return std::size_t{
        (compact_detail::RecordNumbers<
             CompactWriter,
             typename std::remove_cvref_t<F>::value_type::encoder_type,
             true>::value ||
         ...)};
  }(std::type_identity<Fields>{});
  if (fixed && !rows.empty() && rows.size() <= 4 && depth_ == 0 &&
      !root_written_ && !finished_ && !pending_.active && !error_.has_error() &&
      MaxDepth >= 2 + extra_depth) {
    const auto start = output_.size();
    const auto room =
        std::min(rows.size() * (fixed + 64) + 2, output_.max_size() - start);
    if (room >= rows.size() * fixed + 2) {
      bool all_done = false;
      resize_output(start + room, [&](char* data, std::size_t) noexcept -> auto {
        char* cur = data + start;
        char* const end = cur + room - 1;  // reserve 1 byte for ']'
        *cur++ = '[';
        std::size_t count = 0;
        for (const Row& row : rows) {
          const auto available = static_cast<std::size_t>(end - cur);
          if (available < fixed) return start;
          cur = append_record_row(cur, available - fixed, row, count != 0);
          if (!cur) return start;
          ++count;
        }
        *cur++ = ']';
        all_done = true;
        return static_cast<std::size_t>(cur - data);
      });
      if (all_done) {
        root_written_ = true;
        return;
      }
    }
  }
  (void)this->write({0, TokenType::ArrayBegin, 0});
  if (error_) return;
  const bool long_text =
      fixed && ::hosq::detail::record_encode::starts_with_long_text(rows);
  if (long_text)
    ::hosq::detail::record_encode::reserve_record_hint(output_, rows, 4);
  std::size_t index = 0;
  while (fixed && !rows.empty() && MaxDepth - depth_ > extra_depth) {
    const auto start = output_.size();
    auto goal = std::min(rows.size(), std::size_t{256}) * 128;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    if (long_text) goal = std::max(goal, output_.capacity() - start);
#endif
    const auto room = std::min(goal, output_.max_size() - start);
    std::size_t count = 0;
    const bool comma = frame().has_value;
    resize_output(start + room, [&](char* data, std::size_t) noexcept -> auto {
      char* committed = data + start;
      char* end = committed + room;
      for (const Row& row : rows) {
        const auto available = static_cast<std::size_t>(end - committed);
        if (available < fixed) break;
        char* cur =
            append_record_row(committed, available - fixed, row, comma || count);
        if (!cur) break;
        committed = cur;
        ++count;
      }
      return static_cast<std::size_t>(committed - data);
    });
    if (count) {
      frame().has_value = true;
      rows = rows.subspan(count);
      index += count;
    } else {
      // Replay only the uncommitted row, preserving errors and partial
      // output. Later rows can still use the schema-specific writer.
      if (!hosq::encode_at(
              *this, [&]() -> auto { return PathSegment::element(index); },
              [&]() -> auto {
                return ::hosq::detail::encode_native_value(rows.front(), *this);
              }))
        return;
      rows = rows.subspan(1);
      ++index;
    }
  }
  // Handle unsupported schemas and report nesting errors in the ordinary
  // writer.
  for (const Row& row : rows) {
    if (!hosq::encode_at(
            *this, [&]() -> auto { return PathSegment::element(index); },
            [&]() -> auto {
              return ::hosq::detail::encode_native_value(row, *this);
            }))
      return;
    ++index;
  }
  (void)this->write({0, TokenType::ArrayEnd, 0});
}

template <std::size_t MaxDepth>
template <compact_detail::CompactNumber T>
auto CompactWriter<MaxDepth>::write_numbers(std::span<const T> values) -> void {
  (void)this->write({0, TokenType::ArrayBegin, 0});
  if (error_) return;
  // A binary64 spelling fits in 24 bytes including sign and exponent.
  constexpr std::size_t width =
      std::floating_point<T> ? 32 : std::numeric_limits<T>::digits10 + 3;
  while (!values.empty()) {
    const auto start = output_.size();
    const auto count = std::min({values.size(), std::size_t{1024},
                                 (output_.max_size() - start) / width});
    if (count == 0) {
      // The exact spelling may still fit when the worst-case bound does not.
      for (T value : values)
        if (!::hosq::detail::encode_native_value(value, *this)) return;
      break;
    }
    bool valid = true;
    const bool comma = frame().has_value;
    const auto fill = [&](char* data, std::size_t) noexcept -> auto {
      char* cur = data + start;
      for (std::size_t i = 0; i < count; ++i) {
        const T value = values[i];
        if constexpr (std::floating_point<T>) {
          if (!std::isfinite(value)) {
            valid = false;
            break;
          }
        }
        if (comma || i != 0) *cur++ = ',';
        if constexpr (std::floating_point<T>)
          cur = ::hosq::detail::format_real(cur, cur + width - 3, value).ptr;
        else
          cur = std::to_chars(cur, cur + width - 1, value).ptr;
      }
      return static_cast<std::size_t>(cur - data);
    };
    const auto bound = start + width * count;
    resize_output(bound, fill);
    if (!valid) {
      fail_bool(ErrorCode::unsupported_type, "JSON has no non-finite numbers");
      return;
    }
    frame().has_value = true;
    values = values.subspan(count);
  }
  (void)this->write({0, TokenType::ArrayEnd, 0});
}

template <std::size_t MaxDepth>
inline auto CompactWriter<MaxDepth>::append_literal(std::string_view text)
    -> bool {
  if (error_.has_error() || finished_ || pending_.active) [[unlikely]]
    return fail_bool(ErrorCode::invalid_state,
                     "writer cannot accept token in current state");
  const bool key =
      depth_ && frame().kind == FrameKind::object && frame().expecting_key;
  if (!start_scalar(false, key)) return false;
  output_.append(text);
  after_value();
  return true;
}

template <std::size_t MaxDepth>
template <StringLiteral Name>
auto CompactWriter<MaxDepth>::write_named_key() -> bool {
  if constexpr (::hosq::detail::string_codec::copyable_prefix<false>(
                    Name.view()) == Name.size()) {
    // Include the optional comma in the same append as the quoted name.
    static constexpr auto bytes = []() -> auto {
      std::array<char, Name.size() + 4> key{};
      key[0] = ',';
      key[1] = '"';
      std::copy_n(Name.data(), Name.size(), key.data() + 2);
      key[key.size() - 2] = '"';
      key.back() = ':';
      return key;
    }();
    if (!error_.has_error() && !finished_ && !pending_.active && depth_ &&
        frame().kind == FrameKind::object && frame().expecting_key) {
      const auto start = frame().has_value ? 0 : 1;
      output_.append(bytes.data() + start, bytes.size() - start);
      frame().expecting_key = false;
      return true;
    }
  }
  return write_semantic_string(Name.view());
}

template <std::size_t MaxDepth>
inline auto CompactWriter<MaxDepth>::write_semantic_string(std::string_view text)
    -> bool {
  if (error_.has_error()) return false;
  const auto plain = ::hosq::detail::string_codec::copyable_prefix<false>(text);
  const auto tail = text.substr(plain);
  if (!tail.empty() && !::hosq::detail::string_codec::valid_string_tail(tail))
    return fail_bool(ErrorCode::invalid_utf8, "string must be valid UTF-8");
  if (finished_ || pending_.active)
    return fail_bool(ErrorCode::invalid_state,
                     "writer cannot accept token in current state");

  // A caller may encode a view into this writer's own output. Preserve it
  // before the opening quote or comma can reallocate the buffer.
  if (!text.empty() && !std::less<const char*>{}(text.data(), output_.data()) &&
      !std::less<const char*>{}(output_.data() + output_.size(), text.data()))
    return append_string(std::string(text), plain);
  return append_string(text, plain);
}

template <std::size_t MaxDepth>
inline auto CompactWriter<MaxDepth>::append_string(std::string_view text,
                                                   std::size_t plain) -> bool {
  const bool key =
      depth_ && frame().kind == FrameKind::object && frame().expecting_key;
  if (!start_scalar(true, key)) return false;
  output_.append(text.substr(0, plain));
  if (plain != text.size())
    ::hosq::detail::string_codec::append_escaped_body(output_,
                                                      text.substr(plain));
  finish_scalar(true, key);
  return true;
}

}  // namespace hosq::json

namespace hosq {

template <std::size_t MaxDepth>
template <class Row>
auto WriterTraits<json::CompactWriter<MaxDepth>>::contains_output(
    const json::CompactWriter<MaxDepth>& writer, std::span<const Row> rows)
    -> bool {
  return detail::record_encode::rows_contain_output(writer.output_, rows);
}

template <std::size_t MaxDepth>
template <class Row>
void WriterTraits<json::CompactWriter<MaxDepth>>::write_records(
    compact_writer& writer, std::span<const Row> rows) {
  writer.write_records(rows);
}

template <std::size_t MaxDepth>
template <json::compact_detail::CompactNumber T>
auto WriterTraits<json::CompactWriter<MaxDepth>>::write_numbers(
    json::CompactWriter<MaxDepth>& writer, std::span<const T> values) -> void {
  writer.write_numbers(values);
}

template <std::size_t MaxDepth>
template <StringLiteral Name, std::same_as<json::CompactWriter<MaxDepth>> W>
auto WriterTraits<json::CompactWriter<MaxDepth>>::write_key(W& writer) -> bool {
  return writer.template write_named_key<Name>();
}

template <std::size_t MaxDepth>
template <std::same_as<json::CompactWriter<MaxDepth>> W>
auto WriterTraits<json::CompactWriter<MaxDepth>>::write_string(
    W& writer, std::string_view text) -> bool {
  return writer.write_semantic_string(text);
}

template <std::size_t MaxDepth>
template <std::same_as<json::CompactWriter<MaxDepth>> W>
auto WriterTraits<json::CompactWriter<MaxDepth>>::write_literal(
    W& writer, std::string_view formatted) -> bool {
  return writer.append_literal(formatted);
}

}  // namespace hosq
