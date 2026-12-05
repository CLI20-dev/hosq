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

#include "hosq/detail/record_reserve.hh"
#include "hosq/detail/decimal_integer.hh"
#include "hosq/error.hh"
#include "hosq/json/detail/compact_encode.hh"
#include "hosq/json/string_codec.hh"
#include "hosq/reader_base.hh"
#include "hosq/string_literal.hh"
#include "hosq/writer_base.hh"

namespace hosq {

namespace json {

template <std::size_t MaxDepth = 1024>
class CompactWriter {
 public:
  using output_type = std::string_view;
  using buffer_type = std::span<char>;

  explicit CompactWriter(std::string& output) noexcept : output_(output) {}

  CompactWriter(const CompactWriter&) = delete;
  auto operator=(const CompactWriter&) -> CompactWriter& = delete;

  CompactWriter(CompactWriter&&) = delete;
  auto operator=(CompactWriter&&) -> CompactWriter& = delete;

  ~CompactWriter() = default;

  /// Reset writer state for encoding another document into the same buffer.
  /// Does not clear the underlying output string.
  auto reset() noexcept -> void {
    depth_ = 0;
    root_written_ = false;
    finished_ = false;
    pending_ = {};
    error_ = ::hosq::detail::ErrorInfo::ok();
  }

  [[nodiscard]]
  auto write(const WriteRequest& request) -> buffer_type {
    if (error_.has_error() || finished_ || pending_.active) [[unlikely]] {
      return fail(ErrorCode::invalid_state,
                  "writer cannot accept token in current state");
    }
    switch (request.type) {
      case TokenType::ObjectBegin:
        return begin_container(request, FrameKind::object, '{');
      case TokenType::ObjectEnd:
        return end_container(request, FrameKind::object, '}');
      case TokenType::ArrayBegin:
        return begin_container(request, FrameKind::array, '[');
      case TokenType::ArrayEnd:
        return end_container(request, FrameKind::array, ']');
      case TokenType::Scalar:
        return begin_scalar(request);
      case TokenType::End:
        return end_document(request);
      default:
        break;
    }
    return fail(ErrorCode::invalid_token);
  }

  [[nodiscard]]
  auto commit(std::size_t written) -> bool {
    if (error_.has_error() || finished_ || !pending_.active) [[unlikely]] {
      return fail_bool(ErrorCode::invalid_state,
                       "writer commit without pending scalar");
    }
    if (written > pending_.capacity) [[unlikely]] {
      return fail_bool(ErrorCode::invalid_token,
                       "writer commit exceeds reserved capacity");
    }
    output_.resize(pending_.begin + written);
    finish_scalar(pending_.quoted, pending_.role == PendingRole::key);
    pending_ = {};
    return true;
  }

  [[nodiscard]]
  auto error() const -> Error {
    return path_.diagnostic(error_);
  }

  auto append_error_parent(PathSegment segment) -> void {
    path_.reversed.push_back(std::move(segment));
  }

  [[nodiscard]]
  auto output() const noexcept -> std::string_view {
    return output_;
  }

 private:
  friend struct ::hosq::WriterTraits<CompactWriter>;

  template <class>
  friend struct ::hosq::detail::WriterErrorAccess;

  enum class FrameKind : std::uint8_t {
    object,
    array,
  };

  struct Frame {
    FrameKind kind;
    bool has_value;
    bool expecting_key;
  };

  enum class PendingRole : std::uint8_t {
    none,
    key,
    value,
  };

  struct Pending {
    bool active = false;
    bool quoted = false;
    PendingRole role = PendingRole::none;
    std::size_t begin = 0;
    std::size_t capacity = 0;
  };

  [[nodiscard]]
  auto frame() noexcept -> Frame& {
    return stack_[depth_ - 1];
  }

  [[nodiscard]]
  auto frame() const noexcept -> const Frame& {
    return stack_[depth_ - 1];
  }

  auto fail(ErrorCode code, std::string_view detail = "") noexcept
      -> buffer_type {
    if (!error_.has_error()) {
      error_ = ::hosq::detail::ErrorInfo{
          .code = code, .offset = output_.size(), .detail = detail};
    }
    return {};
  }

  auto fail_bool(ErrorCode code, std::string_view detail = "") noexcept -> bool {
    if (!error_.has_error()) {
      error_ = ::hosq::detail::ErrorInfo{
          .code = code, .offset = output_.size(), .detail = detail};
    }
    return false;
  }

  [[nodiscard]]
  auto before_value() -> bool {
    if (depth_ == 0) {
      if (root_written_) [[unlikely]] {
        return fail_bool(ErrorCode::invalid_state,
                         "writer root value already written");
      }
      return true;
    }
    auto& current = frame();
    if (current.kind == FrameKind::array) {
      if (current.has_value) {
        output_.push_back(',');
      }
      return true;
    }
    if (current.expecting_key) [[unlikely]] {
      return fail_bool(ErrorCode::invalid_state,
                       "writer expected object key before value");
    }
    return true;
  }

  [[nodiscard]]
  auto before_key() -> bool {
    if (depth_ == 0 || frame().kind != FrameKind::object ||
        !frame().expecting_key) [[unlikely]] {
      return fail_bool(ErrorCode::invalid_state, "writer expected object key");
    }
    if (frame().has_value) {
      output_.push_back(',');
    }
    return true;
  }

  auto after_value() noexcept -> void {
    if (depth_ == 0) {
      root_written_ = true;
      return;
    }
    auto& current = frame();
    current.has_value = true;
    current.expecting_key = current.kind == FrameKind::object;
  }

  [[nodiscard]]
  auto begin_container(const WriteRequest& request, FrameKind kind, char open)
      -> buffer_type {
    if (request.context != 0) [[unlikely]] {
      return fail(ErrorCode::invalid_token,
                  "container token must not carry scalar context");
    }
    if (depth_ >= MaxDepth) [[unlikely]] {
      return fail(ErrorCode::depth_limit_exceeded,
                  "writer container depth limit");
    }
    if (!before_value()) [[unlikely]] {
      return {};
    }
    output_.push_back(open);
    stack_[depth_++] = Frame{
        .kind = kind,
        .has_value = false,
        .expecting_key = kind == FrameKind::object,
    };
    return {};
  }

  [[nodiscard]]
  auto end_container(const WriteRequest& request, FrameKind kind, char close)
      -> buffer_type {
    if (request.length != 0 || request.context != 0) [[unlikely]] {
      return fail(ErrorCode::invalid_token,
                  "container end token must have zero length and no context");
    }
    if (depth_ == 0 || frame().kind != kind) [[unlikely]] {
      return fail(ErrorCode::invalid_state,
                  "writer closing wrong container type");
    }
    if (kind == FrameKind::object && !frame().expecting_key) [[unlikely]] {
      return fail(ErrorCode::invalid_state,
                  "writer cannot close object before member value");
    }
    output_.push_back(close);
    --depth_;
    after_value();
    return {};
  }

  template <class Fill>
  void resize_output(std::size_t bound, Fill fill) {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    output_.resize_and_overwrite(bound, fill);
#else
    output_.resize(bound);
    output_.resize(fill(output_.data(), bound));
#endif
  }

  // Keys, punctuation and scalar bounds are known from the schema. Reserve
  // those once per row. Only variable-length string bodies spend extra room.
  template <class T>
  static consteval std::size_t record_value_bound() {
    if constexpr (::hosq::detail::IsEncodeOptional<T>::value)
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

  template <class Field>
  static consteval std::size_t record_field_bound() {
    using F = compact_detail::record_field_t<Field>;
    constexpr auto value =
        compact_detail::RecordNumbers<
            CompactWriter, typename F::value_type::encoder_type, true>::value
            ? 2
            : record_value_bound<typename F::value_type::storage_type>();
    constexpr auto name = F::key_literal.view();
    if constexpr (value == 0 ||
                  string_codec::copyable_prefix<false>(name) != name.size())
      return 0;
    return name.size() + 4 + value;
  }

  template <class T>
  static auto append_record_value(char* cur, std::size_t& extra, const T& value)
      -> char* {
    if constexpr (::hosq::detail::IsEncodeOptional<T>::value) {
      return value ? append_record_value(cur, extra, *value) : nullptr;
    } else if constexpr (std::same_as<T, std::string>) {
      if (value.size() > extra) return nullptr;
      *cur++ = '"';
      const auto plain = string_codec::copy_record_prefix(cur, value);
      cur += plain;
      extra -= plain;
      if (plain != value.size()) {
        const auto tail = std::string_view(value).substr(plain);
        char* next = string_codec::copy_record_escaped_tail(cur, tail, extra);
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
        cur = ::hosq::detail::format_json_real(cur, cur + 29, value).ptr;
      } else {
        cur = std::to_chars(cur, cur + record_value_bound<T>(), value).ptr;
      }
    } else {
      return nullptr;
    }
    return cur;
  }

  template <std::integral T>
  static auto write_record_integer(char* cur, T value) -> char* {
    using Unsigned = std::make_unsigned_t<T>;
    bool negative = false;
    if constexpr (std::signed_integral<T>) negative = value < 0;
    const auto raw = static_cast<Unsigned>(value);
    const auto magnitude = negative ? static_cast<Unsigned>(0 - raw) : raw;
    if (magnitude < 10000) {
      if (negative) *cur++ = '-';
      auto digits = static_cast<unsigned>(magnitude);
      const auto* pairs = compact_detail::digit_table.data();
      if (digits >= 100) {
        const auto high = digits / 100;
        const auto one = static_cast<unsigned>(high < 10);
        // With a single leading digit the next pair overwrites the spare
        // byte. The caller has already reserved a full integer-width slot.
        std::memcpy(cur, pairs + high * 2 + one, 2);
        cur += 2 - one;
        digits %= 100;
      } else if (digits < 10) {
        *cur++ = static_cast<char>('0' + digits);
        return cur;
      }
      std::memcpy(cur, pairs + digits * 2, 2);
      return cur + 2;
    }
    if constexpr (sizeof(T) == 4 || sizeof(T) == 8)
      return ::hosq::detail::decimal_integer::write(cur, value);
    return std::to_chars(cur, cur + record_value_bound<T>(), value).ptr;
  }

  template <class T>
  static auto append_record_numbers(char* cur, std::size_t& extra,
                                    const T& value) -> char* {
    if constexpr (::hosq::detail::IsEncodeOptional<T>::value) {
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
          cur = ::hosq::detail::format_json_real(cur, cur + 29, item).ptr;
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
          do {
            next = write_record_integer(next, *item++);
            // The per-element bound also covers this last temporary comma.
            *next++ = ',';
          } while (item != end);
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

  template <class Field>
  static auto append_record_field(char* cur, std::size_t& extra,
                                  const Field& field) -> char* {
    using F = compact_detail::record_field_t<Field>;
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

  template <class Tuple>
  static auto append_record_members(char* cur, std::size_t& extra,
                                    const Tuple& members) -> char* {
    return std::apply(
        [&](const auto&... field) -> char* {
          const bool complete =
              ((cur = append_record_field(cur, extra, field)) && ...);
          return complete ? cur : nullptr;
        },
        members);
  }

  template <class Row>
  static auto append_record_row(char* cur, std::size_t extra, const Row& row,
                                bool comma) -> char* {
    if (comma) *cur++ = ',';
    *cur++ = '{';
    const char* const first_key = cur;
    const auto members = ::hosq::detail::as_tuple(row);
    cur = append_record_members(cur, extra, members);
    if (!cur) return nullptr;
    if (cur == first_key)
      *cur++ = '}';
    else
      cur[-1] = '}';
    return cur;
  }

  template <class Row>
  void write_records(std::span<const Row> rows) {
    using Fields = decltype(::hosq::detail::as_tuple(rows.front()));
    constexpr auto fixed = []<class... F>(std::type_identity<std::tuple<F...>>) {
      if constexpr ((record_field_bound<std::remove_cvref_t<F>>() && ...))
        return (std::size_t{2} + ... +
                record_field_bound<std::remove_cvref_t<F>>());
      else
        return std::size_t{0};
    }(std::type_identity<Fields>{});
    constexpr auto extra_depth = []<class... F>(
                                     std::type_identity<std::tuple<F...>>) {
      return std::size_t{
          (compact_detail::RecordNumbers<CompactWriter,
                                         typename compact_detail::record_field_t<
                                             F>::value_type::encoder_type,
                                         true>::value ||
           ...)};
    }(std::type_identity<Fields>{});
    if (fixed && !rows.empty() && rows.size() <= 4 && depth_ == 0 &&
        !root_written_ && !finished_ && !pending_.active &&
        !error_.has_error() && MaxDepth >= 2 + extra_depth) {
      const auto start = output_.size();
      const auto room =
          std::min(rows.size() * (fixed + 64) + 2, output_.max_size() - start);
      if (room >= rows.size() * fixed + 2) {
        bool all_done = false;
        resize_output(start + room, [&](char* data, std::size_t) noexcept {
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
    (void)write({0, TokenType::ArrayBegin, 0});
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
      resize_output(start + room, [&](char* data, std::size_t) noexcept {
        char* committed = data + start;
        char* end = committed + room;
        for (const Row& row : rows) {
          const auto available = static_cast<std::size_t>(end - committed);
          if (available < fixed) break;
          char* cur = append_record_row(committed, available - fixed, row,
                                        comma || count);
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
                *this, [&] { return PathSegment::element(index); },
                [&] {
                  return ::hosq::detail::encode_native_value(rows.front(),
                                                             *this);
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
              *this, [&] { return PathSegment::element(index); },
              [&] { return ::hosq::detail::encode_native_value(row, *this); }))
        return;
      ++index;
    }
    (void)write({0, TokenType::ArrayEnd, 0});
  }

  template <compact_detail::CompactNumber T>
  auto write_numbers(std::span<const T> values) -> void {
    (void)write({0, TokenType::ArrayBegin, 0});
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
      const auto fill = [&](char* data, std::size_t) noexcept {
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
            cur = ::hosq::detail::format_json_real(cur, cur + width - 3, value)
                      .ptr;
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
    (void)write({0, TokenType::ArrayEnd, 0});
  }

  auto append_literal(std::string_view text) -> bool {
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

  template <StringLiteral Name>
  auto write_named_key() -> bool {
    if constexpr (string_codec::copyable_prefix<false>(Name.view()) ==
                  Name.size()) {
      // Include the optional comma in the same append as the quoted name.
      static constexpr auto bytes = [] {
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

  // Semantic strings bypass the writable-buffer protocol. Validate before
  // emitting punctuation so a failed write preserves the diagnostic offset.
  [[nodiscard]] auto write_semantic_string(std::string_view text) -> bool {
    if (error_.has_error()) return false;
    const auto plain = string_codec::copyable_prefix<false>(text);
    const auto tail = text.substr(plain);
    if (!tail.empty() && !string_codec::valid_string_tail(tail))
      return fail_bool(ErrorCode::invalid_utf8, "string must be valid UTF-8");
    if (finished_ || pending_.active)
      return fail_bool(ErrorCode::invalid_state,
                       "writer cannot accept token in current state");

    // A caller may encode a view into this writer's own output. Preserve it
    // before the opening quote or comma can reallocate the buffer.
    if (!text.empty() &&
        !std::less<const char*>{}(text.data(), output_.data()) &&
        !std::less<const char*>{}(output_.data() + output_.size(), text.data()))
      return append_string(std::string(text), plain);
    return append_string(text, plain);
  }

  auto append_string(std::string_view text, std::size_t plain) -> bool {
    const bool key =
        depth_ && frame().kind == FrameKind::object && frame().expecting_key;
    if (!start_scalar(true, key)) return false;
    output_.append(text.substr(0, plain));
    if (plain != text.size())
      string_codec::append_escaped_body(output_, text.substr(plain));
    finish_scalar(true, key);
    return true;
  }

  auto start_scalar(bool is_string, bool is_key) -> bool {
    if (is_key) {
      if (!is_string) [[unlikely]] {
        return fail_bool(ErrorCode::invalid_token,
                         "object key scalar must be a string");
      }
      if (!before_key()) [[unlikely]] {
        return false;
      }
    } else {
      if (!before_value()) [[unlikely]] {
        return false;
      }
    }
    if (is_string) {
      output_.push_back('"');
    }
    return true;
  }

  auto finish_scalar(bool quoted, bool key) -> void {
    if (quoted) output_.push_back('"');
    if (key) {
      output_.push_back(':');
      frame().expecting_key = false;
    } else {
      after_value();
    }
  }

  [[nodiscard]]
  auto begin_scalar(const WriteRequest& request) -> buffer_type {
    if (request.length == unresolved_length) [[unlikely]] {
      return fail(ErrorCode::invalid_token,
                  "scalar token must have a resolved length");
    }
    const auto context = static_cast<JsonTokenContext>(request.context);
    if (context != JsonTokenContext::string &&
        context != JsonTokenContext::literal) [[unlikely]] {
      return fail(ErrorCode::invalid_token,
                  "scalar token has invalid JSON context");
    }
    const bool is_string = context == JsonTokenContext::string;
    const bool is_key = depth_ != 0 && frame().kind == FrameKind::object &&
                        frame().expecting_key;
    if (!start_scalar(is_string, is_key)) return {};
    const std::size_t begin = output_.size();
    output_.resize(begin + request.length);
    pending_ = Pending{
        .active = true,
        .quoted = is_string,
        .role = is_key ? PendingRole::key : PendingRole::value,
        .begin = begin,
        .capacity = request.length,
    };
    return buffer_type{output_.data() + begin, request.length};
  }

  [[nodiscard]]
  auto end_document(const WriteRequest& request) -> buffer_type {
    if (request.length != 0 || request.context != 0) [[unlikely]] {
      return fail(ErrorCode::invalid_token,
                  "end token must have zero length and no context");
    }
    if (depth_ != 0 || !root_written_) [[unlikely]] {
      return fail(ErrorCode::invalid_state,
                  "document ended before writer stack closed");
    }
    finished_ = true;
    return {};
  }

 private:
  std::string& output_;

  // Each active frame is initialized by begin_container.
  std::array<Frame, MaxDepth> stack_;
  std::size_t depth_{0};

  bool root_written_{false};
  bool finished_{false};

  Pending pending_{};
  ::hosq::detail::WriterErrorPath path_;
  ::hosq::detail::ErrorInfo error_{::hosq::detail::ErrorInfo::ok()};
};

static_assert(WriterConcept<CompactWriter<>>);

}  // namespace json

namespace detail {
template <std::size_t MaxDepth>
struct WriterErrorAccess<json::CompactWriter<MaxDepth>> {
  static auto get(const json::CompactWriter<MaxDepth>& writer) noexcept
      -> ErrorState {
    return {writer.error_.code};
  }
  static void report(json::CompactWriter<MaxDepth>& writer,
                     ErrorInfo error) noexcept {
    if (!writer.error_) writer.error_ = error;
  }
};
}  // namespace detail

template <std::size_t MaxDepth>
struct WriterTraits<json::CompactWriter<MaxDepth>> {
  using compact_writer = json::CompactWriter<MaxDepth>;
  template <class Row>
  static auto contains_output(const json::CompactWriter<MaxDepth>& writer,
                              std::span<const Row> rows) -> bool {
    if (rows.empty()) return false;
    const auto less = std::less<const void*>{};
    return !less(&writer.output_, rows.data()) &&
           less(&writer.output_, rows.data() + rows.size());
  }

  template <class Row>
  static void write_records(compact_writer& writer, std::span<const Row> rows) {
    writer.write_records(rows);
  }

  template <json::compact_detail::CompactNumber T>
  static auto write_numbers(json::CompactWriter<MaxDepth>& writer,
                            std::span<const T> values) -> void {
    writer.write_numbers(values);
  }

  template <StringLiteral Name, std::same_as<json::CompactWriter<MaxDepth>> W>
  static auto write_key(W& writer) -> bool {
    return writer.template write_named_key<Name>();
  }

  template <std::same_as<json::CompactWriter<MaxDepth>> W>
  static auto write_string(W& writer, std::string_view text) -> bool {
    return writer.write_semantic_string(text);
  }
  template <std::same_as<json::CompactWriter<MaxDepth>> W>
  static auto write_literal(W& writer, std::string_view formatted) -> bool {
    return writer.append_literal(formatted);
  }
  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

}  // namespace hosq

namespace hosq::json {
// JSON output is compact by default.
template <std::size_t MaxDepth = 1024>
using Writer = CompactWriter<MaxDepth>;
}  // namespace hosq::json
