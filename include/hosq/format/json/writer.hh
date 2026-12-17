#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/detail/byte_data.hh"
#include "hosq/detail/conversion/decimal/digits.hh"
#include "hosq/detail/conversion/decimal/integer.hh"
#include "hosq/detail/conversion/decimal/real.hh"
#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/detail/direct_object.hh"
#include "hosq/detail/native_encode.hh"
#include "hosq/detail/record_reserve.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/detail/writer_storage.hh"
#include "hosq/dom.hh"
#include "hosq/error.hh"
#include "hosq/format/detail/option.hh"
#include "hosq/format/json/detail/compact_encode.hh"
#include "hosq/format/json/detail/dom_array_jit.hh"
#include "hosq/reader_base.hh"
#include "hosq/string_literal.hh"
#include "hosq/writer_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

namespace json {

struct WriterOptions {
  bool jit = true;
  std::size_t max_depth = 1024;
  bool check_utf8 = true;
  bool pretty = false;
  std::size_t indent_width = 2;
  char indent_char = ' ';
};

namespace fast_doc_detail {

template <auto Config>
struct FastEmitter;

}

/// Not thread-safe. Use a separate writer and output buffer per thread.
template <auto Config = WriterOptions{}>
class Writer {
 public:
  static constexpr auto options = ::hosq::detail::option::resolve_options<WriterOptions, Config>();
  static_assert(options.indent_char == ' ' || options.indent_char == '\t',
                "JSON indentation must use spaces or tabs");
  static_assert(options.indent_width > 0 &&
                    (!options.max_depth ||
                     options.indent_width <=
                         std::numeric_limits<std::size_t>::max() / options.max_depth),
                "JSON indent_width must be positive and fit at maximum depth");
  using output_type = std::string_view;
  using buffer_type = std::span<char>;

  explicit Writer(std::string& output) noexcept;

  Writer(const Writer&) = delete;
  auto operator=(const Writer&) -> Writer& = delete;

  Writer(Writer&&) = delete;
  auto operator=(Writer&&) -> Writer& = delete;

  ~Writer() = default;

  /// Reset writer state for encoding another document into the same buffer.
  /// Does not clear the underlying output string.
  auto reset() noexcept -> void;

  [[nodiscard]]
  auto write(const WriteRequest& request) -> buffer_type;

  [[nodiscard]]
  auto commit(std::size_t written) -> bool;

  [[nodiscard]]
  auto error() const -> Error;

  auto append_error_parent(PathSegment segment) -> void;

  [[nodiscard]]
  auto output() const noexcept -> std::string_view;

 private:
  static constexpr auto MaxDepth = options.max_depth;
  static constexpr auto Jit = options.jit;
  static constexpr auto CheckUtf8 = options.check_utf8;
  friend struct ::hosq::WriterTraits<Writer>;
  friend struct ::hosq::ext::EncodeDom<Writer>;
  friend struct fast_doc_detail::FastEmitter<Config>;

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
  auto frame() noexcept -> Frame&;

  [[nodiscard]]
  auto frame() const noexcept -> const Frame&;

  auto fail(ErrorCode code, std::string_view detail = "") noexcept -> buffer_type;

  auto fail_bool(ErrorCode code, std::string_view detail = "") noexcept -> bool;

  void indent(std::size_t depth);

  [[nodiscard]]
  auto before_value() -> bool;

  [[nodiscard]]
  auto before_key() -> bool;

  auto after_value() noexcept -> void;

  [[nodiscard]]
  auto begin_container(const WriteRequest& request, FrameKind kind, char open) -> buffer_type;

  [[nodiscard]]
  auto end_container(const WriteRequest& request, FrameKind kind, char close) -> buffer_type;

  auto start_scalar(bool is_string, bool is_key) -> bool;

  auto finish_scalar(bool quoted, bool key) -> void;

  [[nodiscard]]
  auto begin_scalar(const WriteRequest& request) -> buffer_type;

  [[nodiscard]]
  auto end_document(const WriteRequest& request) -> buffer_type;

  std::string& output_;

  // Each active frame is initialized by begin_container.
  std::array<Frame, MaxDepth> stack_;
  std::size_t depth_{0};

  bool root_written_{false};
  bool finished_{false};

  Pending pending_{};
  ::hosq::detail::WriterErrorPath path_;
  ::hosq::detail::ErrorInfo error_{::hosq::detail::ErrorInfo::ok()};

  template <class Fill>
  void resize_output(std::size_t bound, Fill fill);

  // Keys, punctuation and scalar bounds are known from the schema. Reserve
  // those once per row. Only variable-length string bodies spend extra room.
  template <class T>
  static consteval auto record_value_bound() -> std::size_t;

  template <class Field>
  static consteval auto record_field_bound() -> std::size_t;

  template <class T>
  static auto append_record_value(char* cur, std::size_t& extra, const T& value) -> char*;

  template <std::integral T>
  static auto write_record_integer(char* cur, T value) -> char*;

  template <class T>
  static auto append_record_numbers(char* cur, std::size_t& extra, const T& value) -> char*;

  template <class Field>
  static auto append_record_field(char* cur, std::size_t& extra, const Field& field) -> char*;

  template <class Row>
  static auto append_record_row(char* cur, std::size_t extra, const Row& row, bool comma) -> char*;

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

  auto try_write_string_mapping(const MappingValue<std::string, std::string>& value) -> bool;

  template <class T>
  auto try_encode_document(const T& value) -> bool;

  auto write_dom(DomView dom) -> bool;
};

static_assert(WriterConcept<Writer<>>);

}  // namespace json

namespace detail {

template <auto Config>
struct WriterErrorAccess<json::Writer<Config>> {
  static auto get(const json::Writer<Config>& writer) noexcept -> ErrorState {
    return {writer.error_.code};
  }

  static void report(json::Writer<Config>& writer, ErrorInfo error) noexcept {
    if (!writer.error_) writer.error_ = error;
  }
};

}  // namespace detail

template <auto Config>
struct WriterTraits<json::Writer<Config>> {
  using compact_writer = json::Writer<Config>;

  template <class Row>
  static auto contains_output(const json::Writer<Config>& writer, std::span<const Row> rows) -> bool;

  template <class Row>
  static void write_records(compact_writer& writer, std::span<const Row> rows);

  template <json::compact_detail::CompactNumber T>
  static auto write_numbers(json::Writer<Config>& writer, std::span<const T> values) -> void;

  template <StringLiteral Name, std::same_as<json::Writer<Config>> W>
  static auto write_key(W& writer) -> bool;

  template <std::same_as<json::Writer<Config>> W>
  static auto write_string(W& writer, std::string_view text) -> bool;

  template <std::same_as<json::Writer<Config>> W>
  static auto write_literal(W& writer, std::string_view formatted) -> bool;

  template <std::same_as<json::Writer<Config>> W>
  static auto try_write_string_mapping(W& writer,
                                       const MappingValue<std::string, std::string>& value) -> bool;

  template <std::same_as<json::Writer<Config>> W, class T>
  static auto try_encode_document(W& writer, const T& value) -> bool;

  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

namespace ext {

template <auto Config>
struct EncodeDom<json::Writer<Config>> {
  auto operator()(DomView dom, json::Writer<Config>& writer) const -> bool;
};

}  // namespace ext

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::json {

template <auto Config>
inline Writer<Config>::Writer(std::string& output) noexcept : output_(output) {}

template <auto Config>
inline auto Writer<Config>::reset() noexcept -> void {
  depth_ = 0;
  root_written_ = false;
  finished_ = false;
  pending_ = {};
  path_.reversed.clear();
  error_ = ::hosq::detail::ErrorInfo::ok();
}

template <auto Config>
inline auto Writer<Config>::write(const WriteRequest& request) -> buffer_type {
  if (error_.has_error() || finished_ || pending_.active) [[unlikely]] {
    return fail(ErrorCode::invalid_state, "writer cannot accept token in current state");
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

template <auto Config>
inline auto Writer<Config>::commit(std::size_t written) -> bool {
  if (error_.has_error() || finished_ || !pending_.active) [[unlikely]] {
    return fail_bool(ErrorCode::invalid_state, "writer commit without pending scalar");
  }
  if (written > pending_.capacity) [[unlikely]] {
    return fail_bool(ErrorCode::invalid_token, "writer commit exceeds reserved capacity");
  }
  output_.resize(pending_.begin + written);
  finish_scalar(pending_.quoted, pending_.role == PendingRole::key);
  pending_ = {};
  return true;
}

template <auto Config>
inline auto Writer<Config>::error() const -> Error {
  return path_.diagnostic(error_);
}

template <auto Config>
inline auto Writer<Config>::append_error_parent(PathSegment segment) -> void {
  path_.reversed.push_back(std::move(segment));
}

template <auto Config>
inline auto Writer<Config>::output() const noexcept -> std::string_view {
  return output_;
}

template <auto Config>
inline auto Writer<Config>::frame() noexcept -> Frame& {
  return stack_[depth_ - 1];
}

template <auto Config>
inline auto Writer<Config>::frame() const noexcept -> const Frame& {
  return stack_[depth_ - 1];
}

template <auto Config>
inline auto Writer<Config>::fail(ErrorCode code, std::string_view detail) noexcept -> buffer_type {
  if (!error_.has_error()) {
    error_ = ::hosq::detail::ErrorInfo{.code = code, .offset = output_.size(), .detail = detail};
  }
  return {};
}

template <auto Config>
inline auto Writer<Config>::fail_bool(ErrorCode code, std::string_view detail) noexcept -> bool {
  if (!error_.has_error()) {
    error_ = ::hosq::detail::ErrorInfo{.code = code, .offset = output_.size(), .detail = detail};
  }
  return false;
}

template <auto Config>
inline void Writer<Config>::indent(std::size_t depth) {
  output_.push_back('\n');
  output_.append(depth * options.indent_width, options.indent_char);
}

template <auto Config>
inline auto Writer<Config>::before_value() -> bool {
  if (depth_ == 0) {
    if (root_written_) [[unlikely]] {
      return fail_bool(ErrorCode::invalid_state, "writer root value already written");
    }
    return true;
  }
  auto& current = frame();
  if (current.kind == FrameKind::array) {
    if (current.has_value) {
      output_.push_back(',');
    }
    if constexpr (options.pretty) indent(depth_);
    return true;
  }
  if (current.expecting_key) [[unlikely]] {
    return fail_bool(ErrorCode::invalid_state, "writer expected object key before value");
  }
  return true;
}

template <auto Config>
inline auto Writer<Config>::before_key() -> bool {
  if (depth_ == 0 || frame().kind != FrameKind::object || !frame().expecting_key) [[unlikely]] {
    return fail_bool(ErrorCode::invalid_state, "writer expected object key");
  }
  if (frame().has_value) {
    output_.push_back(',');
  }
  if constexpr (options.pretty) indent(depth_);
  return true;
}

template <auto Config>
inline auto Writer<Config>::after_value() noexcept -> void {
  if (depth_ == 0) {
    root_written_ = true;
    return;
  }
  auto& current = frame();
  current.has_value = true;
  current.expecting_key = current.kind == FrameKind::object;
}

template <auto Config>
inline auto Writer<Config>::begin_container(const WriteRequest& request, FrameKind kind, char open)
    -> buffer_type {
  if (request.context != 0) [[unlikely]] {
    return fail(ErrorCode::invalid_token, "container token must not carry scalar context");
  }
  if (depth_ >= MaxDepth) [[unlikely]] {
    return fail(ErrorCode::depth_limit_exceeded, "writer container depth limit");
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

template <auto Config>
inline auto Writer<Config>::end_container(const WriteRequest& request, FrameKind kind, char close)
    -> buffer_type {
  if (request.length != 0 || request.context != 0) [[unlikely]] {
    return fail(ErrorCode::invalid_token,
                "container end token must have zero length and no context");
  }
  if (depth_ == 0 || frame().kind != kind) [[unlikely]] {
    return fail(ErrorCode::invalid_state, "writer closing wrong container type");
  }
  if (kind == FrameKind::object && !frame().expecting_key) [[unlikely]] {
    return fail(ErrorCode::invalid_state, "writer cannot close object before member value");
  }
  if constexpr (options.pretty) {
    if (frame().has_value) indent(depth_ - 1);
  }
  output_.push_back(close);
  --depth_;
  after_value();
  return {};
}

template <auto Config>
inline auto Writer<Config>::start_scalar(bool is_string, bool is_key) -> bool {
  if (is_key) {
    if (!is_string) [[unlikely]] {
      return fail_bool(ErrorCode::invalid_token, "object key scalar must be a string");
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

template <auto Config>
inline auto Writer<Config>::finish_scalar(bool quoted, bool key) -> void {
  if (quoted) output_.push_back('"');
  if (key) {
    output_.push_back(':');
    if constexpr (options.pretty) output_.push_back(' ');
    frame().expecting_key = false;
  } else {
    after_value();
  }
}

template <auto Config>
inline auto Writer<Config>::begin_scalar(const WriteRequest& request) -> buffer_type {
  if (request.length == unresolved_length) [[unlikely]] {
    return fail(ErrorCode::invalid_token, "scalar token must have a resolved length");
  }
  const auto context = static_cast<JsonTokenContext>(request.context);
  if (context != JsonTokenContext::string && context != JsonTokenContext::literal) [[unlikely]] {
    return fail(ErrorCode::invalid_token, "scalar token has invalid JSON context");
  }
  const bool is_string = context == JsonTokenContext::string;
  const bool is_key = depth_ != 0 && frame().kind == FrameKind::object && frame().expecting_key;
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

template <auto Config>
inline auto Writer<Config>::end_document(const WriteRequest& request) -> buffer_type {
  if (request.length != 0 || request.context != 0) [[unlikely]] {
    return fail(ErrorCode::invalid_token, "end token must have zero length and no context");
  }
  if (depth_ != 0 || !root_written_) [[unlikely]] {
    return fail(ErrorCode::invalid_state, "document ended before writer stack closed");
  }
  finished_ = true;
  return {};
}

template <auto Config>
template <class Fill>
void Writer<Config>::resize_output(std::size_t bound, Fill fill) {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  output_.resize_and_overwrite(bound, fill);
#else
  output_.resize(bound);
  output_.resize(fill(output_.data(), bound));
#endif
}

template <auto Config>
template <class T>
consteval auto Writer<Config>::record_value_bound() -> std::size_t {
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

template <auto Config>
template <class Field>
consteval auto Writer<Config>::record_field_bound() -> std::size_t {
  using F = std::remove_cvref_t<Field>;
  constexpr auto value =
      compact_detail::RecordNumbers<Writer, typename F::value_type::encoder_type, true>::value
          ? 2
          : record_value_bound<typename F::value_type::storage_type>();
  constexpr auto name = F::key_literal.view();
  if constexpr (value == 0 ||
                ::hosq::detail::string_codec::copyable_prefix<false>(name) != name.size())
    return 0;
  return name.size() + 4 + value;
}

template <auto Config>
template <class T>
auto Writer<Config>::append_record_value(char* cur, std::size_t& extra, const T& value) -> char* {
  if constexpr (::hosq::detail::is_specialization_v<T, std::optional>) {
    return value ? append_record_value(cur, extra, *value) : nullptr;
  } else if constexpr (std::same_as<T, std::string>) {
    if (value.size() > extra) return nullptr;
    *cur++ = '"';
    const auto plain = ::hosq::detail::string_codec::copy_record_prefix(cur, value);
    cur += plain;
    extra -= plain;
    if (plain != value.size()) {
      const auto tail = std::string_view(value.data() + plain, value.size() - plain);
      char* next = (CheckUtf8 ? ::hosq::detail::string_codec::copy_record_escaped_tail
                              : ::hosq::detail::string_codec::copy_trusted_tail)(cur, tail, extra);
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
      cur = write_record_integer(cur, value);
    }
  } else {
    return nullptr;
  }
  return cur;
}

template <auto Config>
template <std::integral T>
auto Writer<Config>::write_record_integer(char* cur, T value) -> char* {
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

template <auto Config>
template <class T>
auto Writer<Config>::append_record_numbers(char* cur, std::size_t& extra, const T& value) -> char* {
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

template <auto Config>
template <class Field>
auto Writer<Config>::append_record_field(char* cur, std::size_t& extra, const Field& field)
    -> char* {
  using F = std::remove_cvref_t<Field>;
  static constexpr auto name = F::key_literal;
  if constexpr (::hosq::detail::IsOmitAbsentField<F>::value) {
    if (!(*field).has_value()) return cur;
  }
  *cur++ = '"';
  cur = std::copy_n(name.data(), name.size(), cur);
  *cur++ = '"';
  *cur++ = ':';
  if constexpr (compact_detail::RecordNumbers<Writer, typename F::value_type::encoder_type,
                                              true>::value) {
    cur = append_record_numbers(cur, extra, *field);
  } else {
    cur = append_record_value(cur, extra, *field);
  }
  if (!cur) return nullptr;
  *cur++ = ',';
  return cur;
}

template <auto Config>
template <class Row>
auto Writer<Config>::append_record_row(char* cur, std::size_t extra, const Row& row, bool comma)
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

template <auto Config>
template <class Row>
void Writer<Config>::write_records(std::span<const Row> rows) {
  using Fields = decltype(::hosq::detail::as_tuple(rows.front()));
  constexpr auto fixed = []<class... F>(std::type_identity<std::tuple<F...>>) -> auto {
    if constexpr ((record_field_bound<std::remove_cvref_t<F>>() && ...))
      return (std::size_t{2} + ... + record_field_bound<std::remove_cvref_t<F>>());
    else
      return std::size_t{0};
  }(std::type_identity<Fields>{});
  constexpr auto extra_depth = []<class... F>(std::type_identity<std::tuple<F...>>) -> auto {
    return std::size_t{
        (compact_detail::RecordNumbers<
             Writer, typename std::remove_cvref_t<F>::value_type::encoder_type, true>::value ||
         ...)};
  }(std::type_identity<Fields>{});
  if (fixed && !rows.empty() && rows.size() <= 4 && depth_ == 0 && !root_written_ && !finished_ &&
      !pending_.active && !error_.has_error() && MaxDepth >= 2 + extra_depth) {
    const auto start = output_.size();
    const auto room = std::min(rows.size() * (fixed + 64) + 2, output_.max_size() - start);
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
  const bool long_text = fixed && ::hosq::detail::record_encode::starts_with_long_text(rows);
  if (long_text) ::hosq::detail::record_encode::reserve_record_hint(output_, rows, 4);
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
        char* cur = append_record_row(committed, available - fixed, row, comma || count);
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
              [&]() -> auto { return ::hosq::detail::encode_native_value(rows.front(), *this); }))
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
            [&]() -> auto { return ::hosq::detail::encode_native_value(row, *this); }))
      return;
    ++index;
  }
  (void)this->write({0, TokenType::ArrayEnd, 0});
}

template <auto Config>
template <compact_detail::CompactNumber T>
auto Writer<Config>::write_numbers(std::span<const T> values) -> void {
  (void)this->write({0, TokenType::ArrayBegin, 0});
  if (error_) return;
  // A binary64 spelling fits in 24 bytes including sign and exponent.
  constexpr std::size_t width = std::floating_point<T> ? 32 : std::numeric_limits<T>::digits10 + 3;
  while (!values.empty()) {
    const auto start = output_.size();
    const auto count =
        std::min({values.size(), std::size_t{1024}, (output_.max_size() - start) / width});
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

template <auto Config>
inline auto Writer<Config>::append_literal(std::string_view text) -> bool {
  if (error_.has_error() || finished_ || pending_.active) [[unlikely]]
    return fail_bool(ErrorCode::invalid_state, "writer cannot accept token in current state");
  const bool key = depth_ && frame().kind == FrameKind::object && frame().expecting_key;
  if (!start_scalar(false, key)) return false;
  output_.append(text);
  after_value();
  return true;
}

template <auto Config>
template <StringLiteral Name>
auto Writer<Config>::write_named_key() -> bool {
  if constexpr (!options.pretty &&
                ::hosq::detail::string_codec::copyable_prefix<false>(Name.view()) == Name.size()) {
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

template <auto Config>
inline auto Writer<Config>::write_semantic_string(std::string_view text) -> bool {
  if (error_.has_error()) return false;
  std::size_t plain = ::hosq::detail::string_codec::copyable_prefix<!CheckUtf8>(text);
  if (CheckUtf8 && plain != text.size()) {
    const auto tail = text.substr(plain);
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
    if (tail.size() >= 16 && ::hosq::detail::valid_utf8_blocks<false, true>(tail)) {
      plain = text.size();
    } else
#elif HOSQ_X86_AVX2_AVAILABLE
    if (tail.size() >= 64 && ::hosq::detail::cpu_supports_avx2() &&
        ::hosq::detail::valid_utf8_plain_x86(tail)) {
      plain = text.size();
    } else
#endif
        if (!::hosq::detail::string_codec::valid_string_tail(tail))
      return fail_bool(ErrorCode::invalid_utf8, "string must be valid UTF-8");
  }
  if (finished_ || pending_.active)
    return fail_bool(ErrorCode::invalid_state, "writer cannot accept token in current state");

  // A caller may encode a view into this writer's own output. Preserve it
  // before the opening quote or comma can reallocate the buffer.
  if (!text.empty() && !std::less<const char*>{}(text.data(), output_.data()) &&
      !std::less<const char*>{}(output_.data() + output_.size(), text.data()))
    return append_string(std::string(text), plain);
  return append_string(text, plain);
}

template <auto Config>
inline auto Writer<Config>::append_string(std::string_view text, std::size_t plain) -> bool {
  const bool key = depth_ && frame().kind == FrameKind::object && frame().expecting_key;
  if (!start_scalar(true, key)) return false;
  output_.append(text.substr(0, plain));
  if (plain != text.size())
    ::hosq::detail::string_codec::append_escaped_body(output_, text.substr(plain));
  finish_scalar(true, key);
  return true;
}

template <auto Config>
inline auto Writer<Config>::try_write_string_mapping(
    const MappingValue<std::string, std::string>& value) -> bool {
  if (error_.has_error() || finished_ || pending_.active || depth_ >= MaxDepth) [[unlikely]]
    return false;
  if (depth_ == 0) {
    if (root_written_) [[unlikely]]
      return false;
  } else if (frame().kind == FrameKind::object && frame().expecting_key) {
    return false;
  }

  const auto& entries = value.entries();
  const char* const out_begin = output_.data();
  const char* const out_end = out_begin + output_.size();
  const bool check_alias = !output_.empty();
  std::size_t total = 3;  // optional comma + '{' + '}'
  for (const auto& [k, v] : entries) {
    if (check_alias) {
      if ((!k.empty() && !std::less<const char*>{}(k.data(), out_begin) &&
           !std::less<const char*>{}(out_end, k.data())) ||
          (!v.empty() && !std::less<const char*>{}(v.data(), out_begin) &&
           !std::less<const char*>{}(out_end, v.data())))
        return false;
    }
    total += k.size() + v.size() + 6;
  }

  const auto copy_plain_utf8 = [](char* dst, const char* src, std::size_t len) noexcept -> bool {
    if constexpr (!CheckUtf8) {
      if (::hosq::detail::string_codec::copyable_prefix<true>({src, len}) != len) return false;
      std::memcpy(dst, src, len);
      return true;
    }
    std::size_t j = 0;
    if (len >= 16) {
      j = ::hosq::detail::string_codec::find_plain_prefix_simd(src, len);
      if (j == len) {
        std::memcpy(dst, src, len);
        return true;
      }
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
      if (len - j >= 16) {
        if (::hosq::detail::valid_utf8_blocks<false, true>(std::string_view(src + j, len - j))) {
          std::memcpy(dst, src, len);
          return true;
        }
        return false;
      }
#elif HOSQ_X86_AVX2_AVAILABLE
      if (len - j >= 64 && ::hosq::detail::cpu_supports_avx2()) {
        if (::hosq::detail::valid_utf8_plain_x86(std::string_view(src + j, len - j))) {
          std::memcpy(dst, src, len);
          return true;
        }
        return false;
      }
#endif
    }
    while (j < len) {
      const auto c = static_cast<unsigned char>(src[j]);
      if (c < 0x80) {
        if (c < 0x20 || c == '"' || c == '\\' || c == 0x7f) return false;
        ++j;
      } else if (c >= 0xe1 && c <= 0xef && c != 0xed) {
        if (j + 2 >= len) return false;
        const auto b1 = static_cast<unsigned char>(src[j + 1]);
        const auto b2 = static_cast<unsigned char>(src[j + 2]);
        if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) return false;
        j += 3;
      } else if (c >= 0xc2 && c <= 0xdf) {
        if (j + 1 >= len || (static_cast<unsigned char>(src[j + 1]) & 0xc0u) != 0x80u) return false;
        j += 2;
      } else {
        return false;
      }
    }
    if (len != 0) std::memcpy(dst, src, len);
    return true;
  };

  const std::size_t start = output_.size();
  const bool need_comma = depth_ != 0 && frame().kind == FrameKind::array && frame().has_value;
  bool ok = true;
  resize_output(start + total, [&](char* data, std::size_t) noexcept -> std::size_t {
    char* cur = data + start;
    if (need_comma) *cur++ = ',';
    *cur++ = '{';
    for (std::size_t i = 0; i < entries.size(); ++i) {
      if (i != 0) *cur++ = ',';
      const auto& [k, v] = entries[i];
      *cur++ = '"';
      if (!copy_plain_utf8(cur, k.data(), k.size())) {
        ok = false;
        return start;
      }
      cur += k.size();
      cur[0] = '"';
      cur[1] = ':';
      cur[2] = '"';
      cur += 3;
      if (!copy_plain_utf8(cur, v.data(), v.size())) {
        ok = false;
        return start;
      }
      cur += v.size();
      *cur++ = '"';
    }
    *cur++ = '}';
    return static_cast<std::size_t>(cur - data);
  });
  if (!ok) return false;
  after_value();
  return true;
}

namespace fast_doc_detail {

using ValuePipeline = ::hosq::detail::DirectValuePipeline;

constexpr auto accepts_key(std::string_view key) -> bool {
  return ::hosq::detail::string_codec::copyable_prefix<false>(key) == key.size();
}

using DirectObject = ::hosq::detail::DirectObject<accepts_key, /*AllowNull=*/true>;

// Keep the typed and DOM emitters' independent string encoders, but use
// the same storage and offset rules when a string grows.
HOSQ_ALWAYS_INLINE void resize_output(std::string& out, std::size_t size) {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  out.resize_and_overwrite(size, [](char*, std::size_t n) noexcept -> std::size_t { return n; });
#else
  out.resize(size);
#endif
}

template <class Buffer>
HOSQ_ALWAYS_INLINE void grow_output(Buffer& buf, std::size_t need) {
  const auto used = static_cast<std::size_t>(buf.cur - buf.out->data());
  std::size_t next = buf.out->size() * 2;
  if (next < used + need) next = used + need + 256;
  resize_output(*buf.out, next);
  buf.cur = buf.out->data() + used;
  buf.end = buf.out->data() + buf.out->size();
}

template <bool CheckUtf8>
struct FastBuf {
  std::string* out;
  char* cur;
  char* end;

  [[gnu::noinline]] void grow(std::size_t need) { fast_doc_detail::grow_output(*this, need); }

  HOSQ_ALWAYS_INLINE void ensure(std::size_t n) {
    if (std::cmp_less(end - cur, n)) [[unlikely]]
      grow(n);
  }

  [[gnu::noinline]] auto write_escaped_string(std::string_view s, std::size_t plain) -> bool {
    const auto tail = s.substr(plain);
    if (CheckUtf8 && !::hosq::detail::string_codec::valid_string_tail(tail)) return false;
    ensure(s.size() * 6 + 16);
    *cur++ = '"';
    if (plain != 0) {
      std::memcpy(cur, s.data(), plain);
      cur += plain;
    }
    const char* p = tail.data();
    const char* const p_end = p + tail.size();
    while (p < p_end) {
      const auto run = ::hosq::detail::string_codec::find_plain_utf8_prefix_simd(
          p, static_cast<std::size_t>(p_end - p));
      if (run != 0) {
        std::memcpy(cur, p, run);
        cur += run;
        p += run;
      }
      if (p == p_end) break;
      cur += ::hosq::detail::string_codec::write_escape(cur, static_cast<unsigned char>(*p++));
    }
    *cur++ = '"';
    return true;
  }

  [[gnu::noinline]] auto write_trusted_string(std::string_view s) -> bool {
    using namespace ::hosq::detail::string_codec;
    const auto room = static_cast<std::size_t>(end - cur) - 2;
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
    const bool narrow = s.size() < 512;
    auto* next =
        narrow ? copy_trusted_blocks<false>(cur + 1, s, room) : copy_trusted_tail(cur + 1, s, room);
#else
    auto* next = copy_trusted_tail(cur + 1, s, room);
#endif
    if (next) {
      *cur = '"';
      *next = '"';
      cur = next + 1;
      return true;
    }
    return write_escaped_string(s, 0);
  }

  HOSQ_ALWAYS_INLINE auto write_string(std::string_view s) -> bool {
    static constexpr auto kPlainAscii = []() -> std::array<std::uint8_t, 256> {
      std::array<std::uint8_t, 256> t{};
      for (int i = 0; i < 0x20; ++i) t[static_cast<std::size_t>(i)] = 1;
      t['"'] = 1;
      t['\\'] = 1;
      for (int i = 0x7f; i < (CheckUtf8 ? 256 : 128); ++i) t[static_cast<std::size_t>(i)] = 1;
      return t;
    }();
    const char* const src = s.data();
    const std::size_t len = s.size();
    ensure(len + 68);
    if (len >= 16) {
      if constexpr (!CheckUtf8) {
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
        // Two in-bounds loads cover 16..32 bytes, including any overlap.
        if (len <= 32) {
          using namespace ::hosq::detail::string_codec;
          const auto first = scan_plain_utf8_block(src);
          const auto last = scan_plain_utf8_block(src + len - 16);
          if (!has_special_byte(vorrq_u8(first, last))) {
            *cur = '"';
            std::memcpy(cur + 1, src, 16);
            std::memcpy(cur + 1 + len - 16, src + len - 16, 16);
            cur[len + 1] = '"';
            cur += len + 2;
            return true;
          }
        }
#endif
        return write_trusted_string(s);
      }
      const auto plain = ::hosq::detail::string_codec::find_plain_prefix_simd(src, len);
      if (plain == len) [[likely]] {
        *cur++ = '"';
        std::memcpy(cur, src, len);
        cur += len;
        *cur++ = '"';
        return true;
      }
      const auto tail = std::string_view(src + plain, len - plain);
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
      if (tail.size() >= 16) {
        *cur++ = '"';
        if (plain != 0) {
          std::memcpy(cur, src, plain);
          cur += plain;
        }
        if (::hosq::detail::valid_utf8_blocks<true, true>(tail, cur)) [[likely]] {
          cur += tail.size();
          *cur++ = '"';
          return true;
        }
        cur -= (plain + 1);
        return write_escaped_string(s, plain);
      }
#elif HOSQ_X86_AVX2_AVAILABLE
      if (tail.size() >= 64 && ::hosq::detail::cpu_supports_avx2()) {
        if (::hosq::detail::valid_utf8_plain_x86(tail)) [[likely]] {
          *cur++ = '"';
          std::memcpy(cur, src, len);
          cur += len;
          *cur++ = '"';
          return true;
        }
        return write_escaped_string(s, plain);
      }
#endif
      return write_escaped_string(s, plain);
    }
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
    if constexpr (!CheckUtf8) {
      if (len >= 8) {
        using namespace ::hosq::detail::string_codec;
        // Pack both ends of an 8..15 byte string into a single vector.
        std::array<char, 16> block{};
        std::memcpy(block.data(), src, 8);
        std::memcpy(block.data() + 8, src + len - 8, 8);
        if (!has_special_byte(scan_plain_utf8_block(block.data()))) {
          *cur = '"';
          std::memcpy(cur + 1, block.data(), 8);
          std::memcpy(cur + 1 + len - 8, block.data() + 8, 8);
          cur[len + 1] = '"';
          cur += len + 2;
          return true;
        }
      }
    }
#endif
    char* const saved = cur;
    *cur++ = '"';
    for (std::size_t j = 0; j < len; ++j) {
      const auto c = static_cast<unsigned char>(src[j]);
      if (kPlainAscii[c] != 0) [[unlikely]] {
        if (!CheckUtf8 || c < 0x80) {
          cur = saved;
          return write_escaped_string(s, j);
        }
        // Validate non-ASCII UTF-8 tail in-place (common for short Japanese
        // strings).
        while (j < len) {
          const auto u = static_cast<unsigned char>(src[j]);
          if (u < 0x80) {
            if (kPlainAscii[u] != 0) [[unlikely]] {
              cur = saved;
              return write_escaped_string(s, j);
            }
            *cur++ = static_cast<char>(u);
            ++j;
          } else if (u >= 0xe1 && u <= 0xef && u != 0xed) {
            if (j + 2 >= len) [[unlikely]] {
              cur = saved;
              return false;
            }
            const auto b1 = static_cast<unsigned char>(src[j + 1]);
            const auto b2 = static_cast<unsigned char>(src[j + 2]);
            if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) [[unlikely]] {
              cur = saved;
              return false;
            }
            cur[0] = static_cast<char>(u);
            cur[1] = static_cast<char>(b1);
            cur[2] = static_cast<char>(b2);
            cur += 3;
            j += 3;
          } else if (u >= 0xc2 && u <= 0xdf) {
            if (j + 1 >= len || (static_cast<unsigned char>(src[j + 1]) & 0xc0u) != 0x80u)
                [[unlikely]] {
              cur = saved;
              return false;
            }
            cur[0] = static_cast<char>(u);
            cur[1] = src[j + 1];
            cur += 2;
            j += 2;
          } else {
            cur = saved;
            return write_escaped_string(s, j);
          }
        }
        *cur++ = '"';
        return true;
      }
      *cur++ = static_cast<char>(c);
    }
    *cur++ = '"';
    return true;
  }
};

template <auto Config>
struct FastEmitter {
  static constexpr auto MaxDepth = Writer<Config>::options.max_depth;
  static constexpr auto CheckUtf8 = Writer<Config>::options.check_utf8;
  FastBuf<CheckUtf8> buf;

  template <class T>
  static consteval auto avg_storage_size() noexcept -> std::size_t {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::same_as<U, std::nullptr_t> || std::same_as<U, bool>) {
      return 6;
    } else if constexpr (std::integral<U>) {
      return 10;
    } else if constexpr (std::floating_point<U>) {
      return 18;
    } else if constexpr (std::same_as<U, std::string> || std::same_as<U, std::string_view>) {
      return 20;
    } else if constexpr (::hosq::detail::is_specialization_v<U, std::optional>) {
      return avg_storage_size<typename U::value_type>();
    } else if constexpr (::hosq::detail::is_writer_sequence_v<U>) {
      return 4 * avg_storage_size<typename U::value_type>() + 2;
    } else if constexpr (::hosq::detail::ObjectSchemaT<U>) {
      return avg_object_size<U>();
    } else {
      return 16;
    }
  }

  template <class T>
  static consteval auto avg_object_size() noexcept -> std::size_t {
    using Tuple = decltype(::hosq::detail::as_tuple(std::declval<const T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) -> std::size_t {
      std::size_t sum = 2;
      ((sum += std::remove_cvref_t<std::tuple_element_t<I, Tuple>>::key_literal.size() + 4 +
               avg_storage_size<typename std::remove_cvref_t<
                   std::tuple_element_t<I, Tuple>>::value_type::storage_type>()),
       ...);
      return sum;
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  }

  template <class T>
  static HOSQ_ALWAYS_INLINE auto estimate_storage_size(const T& v) noexcept -> std::size_t {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::same_as<U, std::nullptr_t> || std::same_as<U, bool>) {
      return 6;
    } else if constexpr (std::integral<U>) {
      return 12;
    } else if constexpr (std::floating_point<U>) {
      return 20;
    } else if constexpr (std::same_as<U, std::string> || std::same_as<U, std::string_view>) {
      return v.size() + 3;
    } else if constexpr (::hosq::detail::is_specialization_v<U, std::optional>) {
      return v.has_value() ? estimate_storage_size(*v) : 0;
    } else if constexpr (::hosq::detail::is_writer_sequence_v<U>) {
      using Item = typename U::value_type;
      // An average row underestimates arrays dominated by long strings.
      // Inspect only field sizes and cap the speculative allocation.
      if constexpr (::hosq::detail::ObjectSchemaT<Item> && requires { std::span<const Item>(v); }) {
        if (::hosq::detail::record_encode::starts_with_long_text(std::span<const Item>(v))) {
          std::size_t total = 2;
          for (const auto& item : v) {
            const auto n = estimate_object_size(item);
            constexpr std::size_t limit = std::size_t{64} * 1024 * 1024;
            if (n >= limit || n + n / 16 + 1 >= limit - total)
              return v.size() * avg_storage_size<Item>() + 2;
            total += n + n / 16 + 1;
          }
          return total;
        }
      }
      return v.size() * avg_storage_size<Item>() + 2;
    } else if constexpr (::hosq::detail::ObjectSchemaT<U>) {
      return estimate_object_size(v);
    } else {
      return 8;
    }
  }

  template <class T>
  static HOSQ_ALWAYS_INLINE auto estimate_object_size(const T& obj) noexcept -> std::size_t {
    std::size_t sum = 2;
    std::apply(
        [&](const auto&... entry) -> void {
          ((sum += [&]() -> std::size_t {
             using Raw = std::remove_cvref_t<decltype(entry)>;
             if constexpr (::hosq::detail::IsOmitAbsentField<Raw>::value) {
               if (!(*entry).has_value()) return 0;
             }
             constexpr auto prefix = Raw::key_literal.size() + 4;
             using Val = typename Raw::value_type::storage_type;
             if constexpr (::hosq::detail::IsMappingValue<Val>::value)
               return prefix + (*entry).size() * 40 + 2;
             else
               return prefix + estimate_storage_size(*entry);
           }()),
           ...);
        },
        ::hosq::detail::as_tuple(obj));
    return sum;
  }

  template <class Seq>
  HOSQ_ALWAYS_INLINE auto emit_sequence(const Seq& v, std::size_t depth) -> bool {
    using T = typename Seq::value_type;
    if (depth >= MaxDepth) [[unlikely]]
      return false;
    if constexpr (std::integral<T> && !std::same_as<T, bool>) {
      buf.ensure(v.size() * 22 + 2);
      char* cur = buf.cur;
      *cur++ = '[';
      for (std::size_t i = 0; i < v.size(); ++i) {
        if (i != 0) *cur++ = ',';
        cur = Writer<Config>::write_record_integer(cur, v[i]);
      }
      *cur++ = ']';
      buf.cur = cur;
      return true;
    } else if constexpr (std::floating_point<T>) {
      buf.ensure(v.size() * 34 + 2);
      char* cur = buf.cur;
      *cur++ = '[';
      for (std::size_t i = 0; i < v.size(); ++i) {
        const auto val = v[i];
        if (!std::isfinite(val)) [[unlikely]]
          return false;
        if (i != 0) *cur++ = ',';
        cur = ::hosq::detail::format_real(cur, cur + 32, static_cast<double>(val)).ptr;
      }
      *cur++ = ']';
      buf.cur = cur;
      return true;
    } else {
      buf.ensure(2);
      *buf.cur++ = '[';
      for (std::size_t i = 0; i < v.size(); ++i) {
        if (i != 0) {
          buf.ensure(1);
          *buf.cur++ = ',';
        }
        if (!emit_storage(v[i], depth + 1)) return false;
      }
      buf.ensure(1);
      *buf.cur++ = ']';
      return true;
    }
  }

  template <class T>
  HOSQ_ALWAYS_INLINE auto emit_storage(const T& v, std::size_t depth) -> bool {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::same_as<U, std::nullptr_t>) {
      buf.ensure(4);
      std::memcpy(buf.cur, "null", 4);
      buf.cur += 4;
      return true;
    } else if constexpr (std::same_as<U, bool>) {
      buf.ensure(5);
      if (v) {
        std::memcpy(buf.cur, "true", 4);
        buf.cur += 4;
      } else {
        std::memcpy(buf.cur, "false", 5);
        buf.cur += 5;
      }
      return true;
    } else if constexpr (std::integral<U>) {
      buf.ensure(24);
      buf.cur = Writer<Config>::write_record_integer(buf.cur, v);
      return true;
    } else if constexpr (std::floating_point<U>) {
      if (!std::isfinite(v)) [[unlikely]]
        return false;
      buf.ensure(36);
      buf.cur = ::hosq::detail::format_real(buf.cur, buf.cur + 32, static_cast<double>(v)).ptr;
      return true;
    } else if constexpr (std::same_as<U, std::string> || std::same_as<U, std::string_view>) {
      return buf.write_string(v);
    } else if constexpr (::hosq::detail::is_specialization_v<U, std::optional>) {
      if (!v.has_value()) return false;
      return emit_storage(*v, depth);
    } else if constexpr (::hosq::detail::is_writer_sequence_v<U>) {
      return emit_sequence(v, depth);
    } else if constexpr (::hosq::detail::ObjectSchemaT<U>) {
      return emit_object(v, depth);
    } else {
      return false;
    }
  }

  template <class Val>
  auto emit_mapping(const Val& v, std::size_t depth) -> bool {
    if (depth >= MaxDepth) [[unlikely]]
      return false;
    const auto& entries = v.entries();
    std::size_t est = 2 + entries.size() * 6;
    for (const auto& kv : entries) est += kv.first.size() + kv.second.size();
    buf.ensure(est + 68);
    *buf.cur++ = '{';
    for (std::size_t i = 0; i < entries.size(); ++i) {
      if (i != 0) *buf.cur++ = ',';
      if (!buf.write_string(entries[i].first)) return false;
      *buf.cur++ = ':';
      if (!buf.write_string(entries[i].second)) return false;
    }
    *buf.cur++ = '}';
    return true;
  }

  template <class T>
  static consteval auto is_scalar_only_object() noexcept -> bool {
    using Tuple = decltype(::hosq::detail::as_tuple(std::declval<const T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) -> bool {
      return ([]<std::size_t Idx>() -> bool {
        using Entry = std::remove_cvref_t<std::tuple_element_t<Idx, Tuple>>;
        if constexpr (::hosq::detail::IsOmitAbsentField<Entry>::value) return false;
        using S = typename Entry::value_type::storage_type;
        return std::same_as<S, bool> || std::same_as<S, std::nullptr_t> || std::integral<S> ||
               std::floating_point<S> || std::same_as<S, std::string> ||
               std::same_as<S, std::string_view>;
      }.template operator()<I>() && ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  }

  template <class T>
  static consteval auto object_fixed_bound() noexcept -> std::size_t {
    using Tuple = decltype(::hosq::detail::as_tuple(std::declval<const T&>()));
    return []<std::size_t... I>(std::index_sequence<I...>) -> std::size_t {
      std::size_t sum = 2;
      ((sum += []<std::size_t Idx>() -> std::size_t {
         using Entry = std::remove_cvref_t<std::tuple_element_t<Idx, Tuple>>;
         using S = typename Entry::value_type::storage_type;
         std::size_t vbound = 0;
         if constexpr (std::same_as<S, bool> || std::same_as<S, std::nullptr_t>)
           vbound = 5;
         else if constexpr (std::integral<S>)
           vbound = 24;
         else if constexpr (std::floating_point<S>)
           vbound = 36;
         else if constexpr (std::same_as<S, std::string> || std::same_as<S, std::string_view>)
           vbound = 2;
         return Entry::key_literal.size() + 4 + vbound;
       }.template operator()<I>()),
       ...);
      return sum;
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  }

  template <class T>
  HOSQ_ALWAYS_INLINE auto emit_object(const T& obj, std::size_t depth) -> bool {
    if (depth >= MaxDepth) [[unlikely]]
      return false;
    if constexpr (is_scalar_only_object<T>()) {
      constexpr std::size_t fixed = object_fixed_bound<T>();
      auto tup = ::hosq::detail::as_tuple(obj);
      std::size_t str_bytes = 0;
      std::apply(
          [&](const auto&... entry) -> void {
            (([&]() -> void {
               using S = typename std::remove_cvref_t<decltype(entry)>::value_type::storage_type;
               if constexpr (std::same_as<S, std::string> || std::same_as<S, std::string_view>) {
                 str_bytes += (*entry).size() + 68;
               }
             }()),
             ...);
          },
          tup);
      buf.ensure(fixed + str_bytes);
      constexpr std::size_t kCount = std::tuple_size_v<decltype(tup)>;
      char* cur = buf.cur;
      bool ok = true;
      [&]<std::size_t... I>(std::index_sequence<I...>) -> void {
        auto emit_member = [&]<std::size_t Idx>() -> bool {
          const auto& entry = std::get<Idx>(tup);
          using Raw = std::remove_cvref_t<decltype(entry)>;
          static constexpr auto key = Raw::key_literal;
          static constexpr auto prefix = []() -> auto {
            std::array<char, key.size() + 4> b{};
            b[0] = (Idx == 0) ? '{' : ',';
            b[1] = '"';
            std::copy_n(key.data(), key.size(), b.data() + 2);
            b[b.size() - 2] = '"';
            b.back() = ':';
            return b;
          }();
          std::memcpy(cur, prefix.data(), prefix.size());
          cur += prefix.size();
          using S = typename Raw::value_type::storage_type;
          const auto& v = *entry;
          if constexpr (std::same_as<S, std::nullptr_t>) {
            cur = std::copy_n("null", 4, cur);
            return true;
          } else if constexpr (std::same_as<S, bool>) {
            if (v) {
              cur = std::copy_n("true", 4, cur);
            } else {
              cur = std::copy_n("false", 5, cur);
            }
            return true;
          } else if constexpr (std::integral<S>) {
            cur = Writer<Config>::write_record_integer(cur, v);
            return true;
          } else if constexpr (std::floating_point<S>) {
            if (!std::isfinite(v)) [[unlikely]]
              return false;
            cur = ::hosq::detail::format_real(cur, cur + 32, static_cast<double>(v)).ptr;
            return true;
          } else {
            buf.cur = cur;
            if (!buf.write_string(v)) return false;
            cur = buf.cur;
            return true;
          }
        };
        ok = (emit_member.template operator()<I>() && ...);
      }(std::make_index_sequence<kCount>{});
      if (!ok) return false;
      if constexpr (kCount == 0) *cur++ = '{';
      *cur++ = '}';
      buf.cur = cur;
      return true;
    } else {
      buf.ensure(2);
      *buf.cur++ = '{';
      bool has_field = false;
      auto emit_member = [&]<class Entry>(const Entry& entry) -> bool {
        using Raw = std::remove_cvref_t<Entry>;
        if constexpr (::hosq::detail::IsOmitAbsentField<Raw>::value) {
          if (!(*entry).has_value()) return true;
        }
        static constexpr auto key = Raw::key_literal;
        static constexpr auto prefix = []() -> auto {
          std::array<char, key.size() + 4> b{};
          b[0] = ',';
          b[1] = '"';
          std::copy_n(key.data(), key.size(), b.data() + 2);
          b[b.size() - 2] = '"';
          b.back() = ':';
          return b;
        }();
        buf.ensure(prefix.size());
        const std::size_t skip = has_field ? 0 : 1;
        std::memcpy(buf.cur, prefix.data() + skip, prefix.size() - skip);
        buf.cur += prefix.size() - skip;
        has_field = true;
        using Enc = typename Raw::value_type::encoder_type;
        using Val = typename Raw::value_type::storage_type;
        if constexpr (std::same_as<Enc, ValuePipeline> ||
                      ::hosq::detail::is_specialization_v<Val, std::optional> ||
                      ::hosq::detail::is_writer_sequence_v<Val>)
          return emit_storage(*entry, depth + 1);
        else if constexpr (::hosq::detail::IsMappingValue<Val>::value)
          return emit_mapping(*entry, depth + 1);
        else
          return false;
      };
      const bool ok =
          std::apply([&](const auto&... entry) -> bool { return (emit_member(entry) && ...); },
                     ::hosq::detail::as_tuple(obj));
      if (!ok) return false;
      buf.ensure(1);
      *buf.cur++ = '}';
      return true;
    }
  }
};

}  // namespace fast_doc_detail

template <auto Config>
template <class T>
inline auto Writer<Config>::try_encode_document(const T& value) -> bool {
  // Let single-field flat record-array documents (e.g., HosqDoc) use the
  // specialized write_records fast path.
  constexpr bool is_single_record_array = []() consteval -> bool {
    if constexpr (!::hosq::detail::ObjectSchemaT<T>) {
      return false;
    } else {
      using Tuple = decltype(::hosq::detail::as_tuple(std::declval<const T&>()));
      if constexpr (std::tuple_size_v<Tuple> != 1) {
        return false;
      } else {
        using Entry = std::remove_cvref_t<std::tuple_element_t<0, Tuple>>;
        using Storage = typename Entry::value_type::storage_type;
        if constexpr (::hosq::detail::is_specialization_v<Storage, std::vector>) {
          return compact_detail::is_record<Writer<Config>, typename Storage::value_type>();
        }
        return false;
      }
    }
  }();
  if constexpr (is_single_record_array || !compact_detail::NativeAdapter<Writer<Config>> ||
                !fast_doc_detail::DirectObject::accepts<T>()) {
    return false;
  } else {
    if (!output_.empty() || error_.has_error() || finished_ || pending_.active || depth_ != 0 ||
        root_written_) [[unlikely]]
      return false;

    const std::size_t est = fast_doc_detail::FastEmitter<Config>::estimate_object_size(value) + 64;
    const std::size_t initial = std::max<std::size_t>(output_.capacity(), est);
    fast_doc_detail::resize_output(output_, initial);
    fast_doc_detail::FastEmitter<Config> emitter{
        .buf = {.out = &output_, .cur = output_.data(), .end = output_.data() + output_.size()}};
    if (!emitter.emit_object(value, 0)) [[unlikely]] {
      output_.clear();
      return false;
    }
    output_.resize(static_cast<std::size_t>(emitter.buf.cur - output_.data()));
    root_written_ = true;
    finished_ = true;
    return true;
  }
}

template <auto Config>
inline auto Writer<Config>::write_dom(DomView dom) -> bool {
  if (dom.empty() || error_.has_error() || finished_ || pending_.active) [[unlikely]] {
    return ::hosq::detail::encode_dom_node(dom, *this);
  }
  if (depth_ == 0) {
    if (root_written_) [[unlikely]]
      return ::hosq::detail::encode_dom_node(dom, *this);
  } else if (frame().kind == FrameKind::object && frame().expecting_key) {
    return ::hosq::detail::encode_dom_node(dom, *this);
  }

  const auto nodes = ::hosq::detail::DomInternalAccess::nodes(dom);
  const auto arena = ::hosq::detail::DomInternalAccess::arena(dom);
  if (!arena.empty() && !std::less<const char*>{}(arena.data(), output_.data()) &&
      !std::less<const char*>{}(output_.data() + output_.size(), arena.data())) {
    return ::hosq::detail::encode_dom_node(dom, *this);
  }

  const std::size_t start = output_.size();

  static constexpr auto kEscTable = []() -> std::array<char, 256> {
    std::array<char, 256> t{};
    for (int i = 0; i < 0x20; ++i) t[static_cast<std::size_t>(i)] = 1;
    t[0x7f] = 1;
    t['"'] = '"';
    t['\\'] = '\\';
    t['\b'] = 'b';
    t['\t'] = 't';
    t['\n'] = 'n';
    t['\f'] = 'f';
    t['\r'] = 'r';
    return t;
  }();

  struct DomBuf {
    std::string* out;
    char* cur;
    char* end;

    [[gnu::noinline]] void grow(std::size_t need) { fast_doc_detail::grow_output(*this, need); }

    HOSQ_ALWAYS_INLINE void ensure(std::size_t n) {
      if (std::cmp_less(end - cur, n)) [[unlikely]]
        grow(n);
    }

#if defined(__APPLE__) && defined(__aarch64__)
    // Reverse the order of full blocks to reduce sensitivity to the relative
    // placement of long plain strings and the output on Apple Silicon.
    [[gnu::noinline]] static void copy_long_plain(char* dst, const char* src, std::size_t size) {
      while (size >= 128) {
        size -= 128;
        std::memcpy(dst + size, src + size, 128);
      }
      std::memcpy(dst, src, size);
    }
#endif

    void write_escaped_tail(const char* p, const char* s_end) {
      ensure(static_cast<std::size_t>(s_end - p) * 6 + 68);
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
      const auto check16 = [](uint8x16_t v) noexcept -> uint8x16_t {
        return vorrq_u8(vorrq_u8(vcltq_u8(v, vdupq_n_u8(0x20)), vceqq_u8(v, vdupq_n_u8('"'))),
                        vorrq_u8(vceqq_u8(v, vdupq_n_u8('\\')), vceqq_u8(v, vdupq_n_u8(0x7f))));
      };
      {
        const auto c = static_cast<unsigned char>(*p++);
        const char esc = kEscTable[c];
        if (esc != 1) [[likely]] {
          cur[0] = '\\';
          cur[1] = esc;
          cur += 2;
        } else {
          cur += ::hosq::detail::string_codec::write_escape(cur, c);
        }
      }
      while (s_end - p >= 16) {
        const auto v = vld1q_u8(::hosq::detail::byte_data(p));
        const auto narrow = vshrn_n_u16(vreinterpretq_u16_u8(check16(v)), 4);
        auto mask = vget_lane_u64(vreinterpret_u64_u8(narrow), 0) & 0x1111111111111111ULL;
        vst1q_u8(::hosq::detail::byte_data(cur), v);
        std::size_t prev = 0;
        while (mask) {
          const auto idx = static_cast<std::size_t>(std::countr_zero(mask)) >> 2;
          cur += idx - prev;
          const auto c = static_cast<unsigned char>(p[idx]);
          const char esc = kEscTable[c];
          if (esc != 1) [[likely]] {
            cur[0] = '\\';
            cur[1] = esc;
            cur += 2;
          } else {
            cur += ::hosq::detail::string_codec::write_escape(cur, c);
          }
          prev = idx + 1;
          // Adjacent escapes leave no plain bytes between them.
          if (!(mask & (0x10ULL << (idx * 4)))) {
            // Move the remaining lanes to the front. Only the run before
            // the next escape or block end commits. ensure() reserves the
            // full store even when there are no lanes left.
            static constexpr uint8x16_t lanes = {0, 1, 2,  3,  4,  5,  6,  7,
                                                 8, 9, 10, 11, 12, 13, 14, 15};
            const auto indices = vaddq_u8(lanes, vdupq_n_u8(static_cast<std::uint8_t>(prev)));
            vst1q_u8(::hosq::detail::byte_data(cur), vqtbl1q_u8(v, indices));
          }
          mask &= mask - 1;
        }
        cur += 16 - prev;
        p += 16;
      }
#endif
      while (p < s_end) {
        const auto c = static_cast<unsigned char>(*p++);
        const char esc = kEscTable[c];
        if (esc != 0) [[unlikely]] {
          if (esc != 1) [[likely]] {
            cur[0] = '\\';
            cur[1] = esc;
            cur += 2;
          } else {
            cur += ::hosq::detail::string_codec::write_escape(cur, c);
          }
        } else {
          *cur++ = static_cast<char>(c);
        }
      }
      *cur++ = '"';
    }

    void write_string(std::string_view s) {
      const char* p = s.data();
      const std::size_t n = s.size();
      const char* const s_end = p + n;
      ensure(n + 68);
      *cur++ = '"';
      if (n < 16) {
        while (p < s_end) {
          const auto c = static_cast<unsigned char>(*p);
          if (kEscTable[c] != 0) [[unlikely]] {
            write_escaped_tail(p, s_end);
            return;
          }
          *cur++ = static_cast<char>(c);
          ++p;
        }
        *cur++ = '"';
        return;
      }
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
      const auto check16 = [](uint8x16_t v) noexcept -> uint8x16_t {
        return vorrq_u8(vorrq_u8(vcltq_u8(v, vdupq_n_u8(0x20)), vceqq_u8(v, vdupq_n_u8('"'))),
                        vorrq_u8(vceqq_u8(v, vdupq_n_u8('\\')), vceqq_u8(v, vdupq_n_u8(0x7f))));
      };
      while (s_end - p >= 64) {
        const auto* sp = ::hosq::detail::byte_data(p);
        auto* dp = ::hosq::detail::byte_data(cur);
        const uint8x16_t v0 = vld1q_u8(sp);
        const uint8x16_t v1 = vld1q_u8(sp + 16);
        const uint8x16_t v2 = vld1q_u8(sp + 32);
        const uint8x16_t v3 = vld1q_u8(sp + 48);
        vst1q_u8(dp, v0);
        vst1q_u8(dp + 16, v1);
        vst1q_u8(dp + 32, v2);
        vst1q_u8(dp + 48, v3);
        const uint8x16_t s0 = check16(v0);
        const uint8x16_t s1 = check16(v1);
        const uint8x16_t s2 = check16(v2);
        const uint8x16_t s3 = check16(v3);
        const uint8x16_t any = vorrq_u8(vorrq_u8(s0, s1), vorrq_u8(s2, s3));
        const uint8x8_t narrow = vshrn_n_u16(vreinterpretq_u16_u8(any), 4);
        if (vget_lane_u64(vreinterpret_u64_u8(narrow), 0) != 0) [[unlikely]] {
          std::size_t pos = 0;
          if (vmaxvq_u8(s0) != 0) {
            pos = ::hosq::detail::string_codec::first_special_byte(s0);
          } else if (vmaxvq_u8(s1) != 0) {
            pos = 16 + ::hosq::detail::string_codec::first_special_byte(s1);
          } else if (vmaxvq_u8(s2) != 0) {
            pos = 32 + ::hosq::detail::string_codec::first_special_byte(s2);
          } else {
            pos = 48 + ::hosq::detail::string_codec::first_special_byte(s3);
          }
          p += pos;
          cur += pos;
          write_escaped_tail(p, s_end);
          return;
        }
        p += 64;
        cur += 64;
      }
      while (s_end - p >= 16) {
        const uint8x16_t v = vld1q_u8(::hosq::detail::byte_data(p));
        vst1q_u8(::hosq::detail::byte_data(cur), v);
        const uint8x16_t special = check16(v);
        const uint8x8_t narrow = vshrn_n_u16(vreinterpretq_u16_u8(special), 4);
        const std::uint64_t mask = vget_lane_u64(vreinterpret_u64_u8(narrow), 0);
        if (mask != 0) [[unlikely]] {
          const auto pos = static_cast<std::size_t>(std::countr_zero(mask)) >> 2;
          p += pos;
          cur += pos;
          write_escaped_tail(p, s_end);
          return;
        }
        p += 16;
        cur += 16;
      }
#elif defined(__SSE2__)
      while (s_end - p >= 16) {
        std::memcpy(cur, p, 16);
        const auto flags = ::hosq::detail::string_codec::scan_plain_utf8_block(p);
        if (flags != 0) [[unlikely]] {
          const auto pos = ::hosq::detail::string_codec::first_special_byte(flags);
          p += pos;
          cur += pos;
          write_escaped_tail(p, s_end);
          return;
        }
        p += 16;
        cur += 16;
      }
#endif
      while (p < s_end) {
        const auto c = static_cast<unsigned char>(*p);
        if (kEscTable[c] != 0) [[unlikely]] {
          write_escaped_tail(p, s_end);
          return;
        }
        *cur++ = static_cast<char>(c);
        ++p;
      }
      *cur++ = '"';
    }
  };

  // The arena already includes the wire punctuation on a fresh parse.
  // Allow for quotes and separators on edited or compacted documents.
  const std::size_t initial =
      std::max(start + arena.size() + nodes.size() * 3 + 128, output_.capacity());
  fast_doc_detail::resize_output(output_, initial);
  DomBuf buf{&output_, output_.data() + start, output_.data() + output_.size()};

  if (depth_ > 0 && frame().kind == FrameKind::array && frame().has_value) {
    buf.ensure(1);
    *buf.cur++ = ',';
  }

  const auto* const nodes_ptr = nodes.data();
  const char* const arena_ptr = arena.data();
  const auto immutable_size = ::hosq::detail::DomInternalAccess::immutable_arena_size(dom);

  // Only exact six-place decimal magnitudes below 4294 carry this hint.
  auto write_fixed = [](char* dst, double value) HOSQ_ALWAYS_INLINE_ATTR -> char* {
    if (std::signbit(value)) *dst++ = '-';
    const auto magnitude = std::abs(value);
    const auto whole = static_cast<unsigned>(magnitude);
    const auto part = static_cast<unsigned>(std::round(magnitude * 1000000.0)) - whole * 1000000u;
    return ::hosq::detail::real_format::write_decimal_parts(dst, whole, part);
  };

  auto write_array_integer = [](char* dst, std::int64_t value) HOSQ_ALWAYS_INLINE_ATTR -> char* {
    namespace decimal = ::hosq::detail::decimal_integer;
    const bool negative = value < 0;
    const auto bits = static_cast<std::uint64_t>(value);
    const auto magnitude = negative ? std::uint64_t{0} - bits : bits;
    *dst = '-';
    dst += negative;
    if (magnitude < 100'000'000) {
      return decimal::u64_len_1_8(dst, static_cast<std::uint32_t>(magnitude));
    }
    if (magnitude <= std::numeric_limits<std::uint32_t>::max()) {
      return decimal::u32_10(dst, static_cast<std::uint32_t>(magnitude));
    }
    if (magnitude < 1'000'000'000'000'000'000ull) [[unlikely]] {
      return decimal::write_magnitude(dst, magnitude);
    }
    // A 19-digit signed magnitude has a three-digit leading group.
    constexpr std::uint64_t base = 100'000'000;
    const auto upper = decimal::div_1e8(magnitude);
    const auto high = static_cast<std::uint32_t>(decimal::div_1e8(upper));
    const auto middle = static_cast<std::uint32_t>(upper - high * base);
    const auto low = static_cast<std::uint32_t>(magnitude - upper * base);
    dst = decimal::u32_4(dst, high);
    dst = decimal::u64_len_8(dst, middle);
    return decimal::u64_len_8(dst, low);
  };

  struct EmitFrame {
    std::uint32_t next_pos;
    bool is_object;
  };

  // Each push writes both fields. Only popped frames are read.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
  std::array<EmitFrame, MaxDepth> frames;
  auto* const stack = frames.data();
  std::size_t sp = 0;

  const auto root_idx = ::hosq::detail::DomInternalAccess::root(dom);
  const auto& root = nodes_ptr[root_idx];
  char* cur = buf.cur;
  char* end = buf.end;
  auto ensure_local = [&](std::size_t need) HOSQ_ALWAYS_INLINE_ATTR -> void {
    if (std::cmp_less(end - cur, need)) [[unlikely]] {
      buf.cur = cur;
      buf.grow(need);
      cur = buf.cur;
      end = buf.end;
    }
  };
  auto write_str_local = [&](const ::hosq::detail::DomNode& node, bool is_key)
                             HOSQ_ALWAYS_INLINE_ATTR -> void {
    if (node.aux == ::hosq::detail::kDomPlainJsonString) [[likely]] {
      const std::uint32_t len = node.count;
      const std::uint64_t off = node.offset();
      if (len <= 16 && off + 16 <= immutable_size) [[likely]] {
        *cur++ = '"';
        std::memcpy(cur, arena_ptr + off, 16);
        cur += len;
        *cur++ = '"';
        if (is_key) *cur++ = ':';
        return;
      }
      // Borrowed input and lazy escapes forbid reading beyond this slice.
      // Overlap two fixed-width copies within the string, including for keys.
      if (len <= 16) {
        *cur++ = '"';
        const char* const src = arena_ptr + off;
        if (len >= 8) {
          std::memcpy(cur, src, 8);
          std::memcpy(cur + (len - 8), src + (len - 8), 8);
        } else if (len >= 4) {
          std::memcpy(cur, src, 4);
          std::memcpy(cur + (len - 4), src + (len - 4), 4);
        } else if (len != 0) {
          cur[0] = src[0];
          cur[len / 2] = src[len / 2];
          cur[len - 1] = src[len - 1];
        }
        cur += len;
        *cur++ = '"';
        if (is_key) *cur++ = ':';
        return;
      }
      // All value paths have at least 64 bytes available. Never read
      // past the arena or across a string that can be decoded lazily.
      if (!is_key && len <= 32 && off + 32 <= immutable_size) {
        *cur++ = '"';
        std::memcpy(cur, arena_ptr + off, 32);
        cur += len;
        *cur++ = '"';
        return;
      }
      ensure_local(static_cast<std::size_t>(len) + 68);
      *cur++ = '"';
#if defined(__APPLE__) && defined(__aarch64__)
      if (len >= 1024) [[unlikely]] {
        DomBuf::copy_long_plain(cur, arena_ptr + off, len);
      } else
#endif
      {
        std::memcpy(cur, arena_ptr + off, len);
      }
      cur += len;
      *cur++ = '"';
      if (is_key) *cur++ = ':';
      return;
    }
    buf.cur = cur;
    buf.write_string(::hosq::detail::DomInternalAccess::string_at(dom, node));
    cur = buf.cur;
    end = buf.end;
    if (is_key) {
      ensure_local(65);
      *cur++ = ':';
    }
  };

  // Keys leave at least 64 bytes for the value. Array and root callers
  // reserve that space explicitly.
  auto emit_scalar = [&](const ::hosq::detail::DomNode& val, bool member)
                         HOSQ_ALWAYS_INLINE_ATTR -> bool {
    switch (val.kind) {
      case DomKind::String:
        write_str_local(val, false);
        return true;
      case DomKind::Int64:
        cur = write_record_integer(cur, std::bit_cast<std::int64_t>(val.bits()));
        return true;
      case DomKind::Uint64:
        cur = write_record_integer(cur, val.bits());
        return true;
      case DomKind::Double: {
        const auto d = std::bit_cast<double>(val.bits());
        if (val.aux != 0) {
          cur = write_fixed(cur, d);
          return true;
        }
        if (!std::isfinite(d)) [[unlikely]]
          return false;
        // Exact multiples of 2^-10 below 10000 have a decimal grid
        // wider than one binary64 ULP. Trim their trailing zeroes.
        const auto mag = std::abs(d);
        if (member && mag >= 1 && mag < 10000) {
          const auto scaled = mag * 1024;
          const auto units = static_cast<std::uint32_t>(scaled);
          const auto fraction = units & 1023u;
          if (scaled == units && fraction) {
            if (d < 0) *cur++ = '-';
            namespace decimal = ::hosq::detail::decimal_integer;
            cur = decimal::u64_len_1_8(cur, units >> 10);
            *cur++ = '.';
            // 10^10 / 2^10 = 5^10.
            const auto digits = fraction * 9765625ULL;
            const auto hi = static_cast<unsigned>(digits / 100000000);
            std::memcpy(
                cur, ::hosq::detail::decimal_digit_pairs.data() + static_cast<std::size_t>(hi) * 2,
                2);
            cur = decimal::u64_len_8(cur + 2, static_cast<std::uint32_t>(digits % 100000000));
            cur -= std::countr_zero(fraction);
            return true;
          }
        }
        cur = ::hosq::detail::format_real(cur, cur + 32, d).ptr;
        return true;
      }
      case DomKind::Bool:
        cur = val.aux ? std::copy_n("true", 4, cur) : std::copy_n("false", 5, cur);
        return true;
      case DomKind::Null:
        cur = std::copy_n("null", 4, cur);
        return true;
      default:
        return false;
    }
  };

  bool ok = true;
  if (root.kind != DomKind::Array && root.kind != DomKind::Object) {
    ensure_local(64);
    ok = emit_scalar(root, false);
  } else if (depth_ >= MaxDepth) {
    ok = false;
  } else {
#if defined(HOSQ_JSON_DOM_NATIVE_KEYS) && defined(__aarch64__)
    detail::DomArrayWriterJit array_writer;
#endif
    bool is_object = root.kind == DomKind::Object;
    std::uint32_t pos = ::hosq::detail::dom_first_child(root);
    std::uint32_t ctn_count = root.count;
    bool first = true;
    ensure_local(2);
    *cur++ = is_object ? '{' : '[';

    for (;;) {
      bool descended = false;
      if (!is_object) {
        // Reserve once for a homogeneous array before writing its elements.
        if (first && pos != ::hosq::detail::kDomNullIdx) {
          const auto first_kind = nodes_ptr[pos].kind;
          const bool short_codes = first_kind == DomKind::String && nodes_ptr[pos].count == 4;
          // In a run of adjacent four-byte strings, each output slot is
          // seven bytes including the comma. Leave the final element and
          // any nonmatching suffix to the ordinary loop below.
          if constexpr (std::endian::native == std::endian::little && sizeof(std::size_t) >= 8) {
            if (short_codes && ctn_count >= 3 && ctn_count <= nodes.size() - pos &&
                immutable_size >= 4) {
              const auto last = pos + ctn_count - 1;
              ensure_local(static_cast<std::size_t>(ctn_count) * 7);
              // Comparing the first eight bytes checks the kind, the plain
              // string hint, zero high offset bits and the sibling link.
              using Node = ::hosq::detail::DomNode;
              static_assert(offsetof(Node, kind) == 0 && offsetof(Node, aux) == 1 &&
                            offsetof(Node, extra) == 2 && offsetof(Node, next_sibling) == 4);
              constexpr auto tag = static_cast<unsigned>(DomKind::String) |
                                   (::hosq::detail::kDomPlainJsonString << 8);
              while (pos < last) {
                const auto& node = nodes_ptr[pos];
                std::uint64_t header{};
                std::memcpy(&header, &node, 8);
                if (header != (tag | (std::uint64_t{pos + 1} << 32)) || node.count != 4 ||
                    node.index > immutable_size - 4)
                  break;
                std::uint32_t word{};
                std::memcpy(&word, arena_ptr + node.index, 4);
                // The eighth byte is overwritten by the following element.
                const auto packed = (std::uint64_t{word} << 8) | 0x002c220000000022ULL;
                std::memcpy(cur, &packed, 8);
                cur += 7;
                ++pos;
              }
            }
          }
#if defined(HOSQ_JSON_DOM_NATIVE_KEYS) && defined(__aarch64__)
          if (first_kind == DomKind::String && !short_codes && ctn_count >= 16 && Jit &&
              (ctn_count >= 1024 || nodes.size() >= 8192) && ctn_count <= nodes.size() - pos &&
              nodes_ptr[pos].aux == ::hosq::detail::kDomPlainJsonString &&
              nodes_ptr[pos].count <= 8) {
            using Node = ::hosq::detail::DomNode;
            static_assert(sizeof(Node) == 16 && offsetof(Node, kind) == 0 &&
                          offsetof(Node, aux) == 1 && offsetof(Node, extra) == 2 &&
                          offsetof(Node, next_sibling) == 4 && offsetof(Node, count) == 8 &&
                          offsetof(Node, index) == 12);
            // Only advance on success. A miss overwrites the speculative
            // prefix through the ordinary loop, including non-adjacent nodes.
            const auto width = nodes_ptr[pos].count;
            const auto header = static_cast<unsigned>(DomKind::String) |
                                (::hosq::detail::kDomPlainJsonString << 8) |
                                (std::uint64_t{pos + 1} << 32);
            ensure_local(static_cast<std::size_t>(ctn_count) * (width + 3) + 8);
            if (auto* next = array_writer.write(cur, nodes_ptr + pos, arena_ptr, immutable_size,
                                                header, width, ctn_count - 1)) {
              cur = next;
              pos += ctn_count - 1;
            }
          }
#endif
          if (first_kind == DomKind::Int64) {
            ensure_local(static_cast<std::size_t>(ctn_count) * 22 + 4);
            // Walk adjacent siblings directly while the links confirm the
            // next index. Keep the null sentinel out of the expected range.
            if (ctn_count > 8 && ctn_count < ::hosq::detail::kDomNullIdx - pos) {
              const auto* node = nodes_ptr + pos;
              for (std::uint32_t next = pos + 1;
                   node->kind == DomKind::Int64 && node->next_sibling == next; ++node, ++next) {
                cur = write_array_integer(cur, std::bit_cast<std::int64_t>(node->bits()));
                *cur++ = ',';
              }
              pos = static_cast<std::uint32_t>(node - nodes_ptr);
            }
            for (;;) {
              const auto& n = nodes_ptr[pos];
              if (n.kind != DomKind::Int64) [[unlikely]] {
                // The preceding element has already emitted the comma.
                break;
              }
              cur = write_array_integer(cur, std::bit_cast<std::int64_t>(n.bits()));
              pos = n.next_sibling;
              if (pos == ::hosq::detail::kDomNullIdx) [[unlikely]]
                break;
              *cur++ = ',';
            }
          } else if (first_kind == DomKind::Double) {
            ensure_local(static_cast<std::size_t>(ctn_count) * 34 + 4);
            for (;;) {
              const auto& n = nodes_ptr[pos];
              if (n.kind != DomKind::Double) [[unlikely]] {
                // The preceding element has already emitted the comma.
                break;
              }
              const auto d = std::bit_cast<double>(n.bits());
              if (n.aux != 0) {
                cur = write_fixed(cur, d);
              } else {
                if (!std::isfinite(d)) [[unlikely]] {
                  ok = false;
                  break;
                }
                // Inline fractional formatting inside the reserved array.
                if (std::trunc(d) == d) {
                  cur = ::hosq::detail::format_real(cur, cur + 32, d).ptr;
                } else if (auto* next =
                               ::hosq::detail::real_format::try_write_fraction(cur, cur + 32, d)) {
                  cur = next;
                } else {
                  cur = std::to_chars(cur, cur + 32, d).ptr;
                }
              }
              pos = n.next_sibling;
              if (pos == ::hosq::detail::kDomNullIdx) [[unlikely]]
                break;
              *cur++ = ',';
            }
            if (!ok) break;
          }
        }
        while (pos != ::hosq::detail::kDomNullIdx) {
          if (!first) {
            ensure_local(1);
            *cur++ = ',';
          }
          first = false;
          const auto& val = nodes_ptr[pos];
          const std::uint32_t next_pos = val.next_sibling;
          if (val.kind == DomKind::Array || val.kind == DomKind::Object) {
            if (depth_ + sp + 1 >= MaxDepth) [[unlikely]] {
              ok = false;
              break;
            }
            stack[sp++] = {.next_pos = next_pos, .is_object = false};
            is_object = val.kind == DomKind::Object;
            pos = ::hosq::detail::dom_first_child(val);
            ctn_count = val.count;
            first = true;
            ensure_local(2);
            *cur++ = is_object ? '{' : '[';
            descended = true;
            break;
          }
          ensure_local(64);
          ok = emit_scalar(val, false);
          if (!ok) break;
          pos = next_pos;
        }
      } else {
        while (pos != ::hosq::detail::kDomNullIdx) {
          ensure_local(88);
          if (!first) *cur++ = ',';
          first = false;
          const auto& key = nodes_ptr[pos];
          if (key.kind != DomKind::String) [[unlikely]] {
            ok = false;
            break;
          }
          write_str_local(key, true);
          const auto& val = nodes_ptr[key.next_sibling];
          const std::uint32_t next_pos = val.next_sibling;
          if (val.kind == DomKind::Array && val.count == 0) {
            if (depth_ + sp + 1 >= MaxDepth) [[unlikely]] {
              ok = false;
              break;
            }
            *cur++ = '[';
            *cur++ = ']';
            pos = next_pos;
            continue;
          }
          if (val.kind == DomKind::Array || val.kind == DomKind::Object) {
            if (depth_ + sp + 1 >= MaxDepth) [[unlikely]] {
              ok = false;
              break;
            }
            stack[sp++] = {.next_pos = next_pos, .is_object = true};
            is_object = val.kind == DomKind::Object;
            pos = ::hosq::detail::dom_first_child(val);
            ctn_count = val.count;
            first = true;
            ensure_local(2);
            *cur++ = is_object ? '{' : '[';
            descended = true;
            break;
          }
          ok = emit_scalar(val, true);
          if (!ok) break;
          pos = next_pos;
        }
      }
      if (!ok) break;
      if (descended) continue;
      ensure_local(1);
      *cur++ = is_object ? '}' : ']';
      if (sp == 0) break;
      {
        const auto parent = stack[--sp];
        pos = parent.next_pos;
        is_object = parent.is_object;
        first = false;
      }
    }
  }
  if (!ok) {
    output_.resize(start);
    return ::hosq::detail::encode_dom_node(dom, *this);
  }
  output_.resize(static_cast<std::size_t>(cur - output_.data()));
  after_value();
  return true;
}

}  // namespace hosq::json

namespace hosq {

template <auto Config>
template <class Row>
auto WriterTraits<json::Writer<Config>>::contains_output(const json::Writer<Config>& writer,
                                                         std::span<const Row> rows) -> bool {
  return detail::record_encode::rows_contain_output(writer.output_, rows);
}

template <auto Config>
template <class Row>
void WriterTraits<json::Writer<Config>>::write_records(compact_writer& writer,
                                                       std::span<const Row> rows) {
  writer.write_records(rows);
}

template <auto Config>
template <json::compact_detail::CompactNumber T>
auto WriterTraits<json::Writer<Config>>::write_numbers(json::Writer<Config>& writer,
                                                       std::span<const T> values) -> void {
  writer.write_numbers(values);
}

template <auto Config>
template <StringLiteral Name, std::same_as<json::Writer<Config>> W>
auto WriterTraits<json::Writer<Config>>::write_key(W& writer) -> bool {
  return writer.template write_named_key<Name>();
}

template <auto Config>
template <std::same_as<json::Writer<Config>> W>
auto WriterTraits<json::Writer<Config>>::write_string(W& writer, std::string_view text) -> bool {
  return writer.write_semantic_string(text);
}

template <auto Config>
template <std::same_as<json::Writer<Config>> W>
auto WriterTraits<json::Writer<Config>>::write_literal(W& writer, std::string_view formatted)
    -> bool {
  return writer.append_literal(formatted);
}

template <auto Config>
template <std::same_as<json::Writer<Config>> W>
auto WriterTraits<json::Writer<Config>>::try_write_string_mapping(
    W& writer, const MappingValue<std::string, std::string>& value) -> bool {
  if constexpr (W::options.pretty)
    return false;
  else
    return writer.try_write_string_mapping(value);
}

template <auto Config>
template <std::same_as<json::Writer<Config>> W, class T>
auto WriterTraits<json::Writer<Config>>::try_encode_document(W& writer, const T& value) -> bool {
  if constexpr (W::options.pretty)
    return false;
  else
    return writer.try_encode_document(value);
}

namespace ext {

template <auto Config>
auto EncodeDom<json::Writer<Config>>::operator()(DomView dom, json::Writer<Config>& writer) const
    -> bool {
  if constexpr (json::Writer<Config>::options.pretty)
    return EncodeDomDefault<json::Writer<Config>>{}(dom, writer);
  else
    return writer.write_dom(dom);
}

}  // namespace ext

}  // namespace hosq
