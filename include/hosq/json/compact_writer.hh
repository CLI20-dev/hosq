#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "hosq/error.hh"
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
  auto error() const noexcept -> Error {
    return error_;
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
    if (!tail.empty() &&
        ::hosq::detail::invalid_utf8_offset(tail) != tail.size())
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
  // Semantic string writes preserve sources that alias the output buffer.
  using borrowed_string_writer = json::CompactWriter<MaxDepth>;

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
