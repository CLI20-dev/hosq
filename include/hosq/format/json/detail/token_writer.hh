#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/error.hh"
#include "hosq/reader_base.hh"
#include "hosq/writer_base.hh"

namespace hosq::json {

template <std::size_t, bool, bool>
class CompactWriter;

}

namespace hosq::json::detail {

template <std::size_t MaxDepth = 1024>
class TokenWriter {
 public:
  using output_type = std::string_view;
  using buffer_type = std::span<char>;

  explicit TokenWriter(std::string& output) noexcept : output_(output) {}

  TokenWriter(const TokenWriter&) = delete;
  auto operator=(const TokenWriter&) -> TokenWriter& = delete;

  TokenWriter(TokenWriter&&) = delete;
  auto operator=(TokenWriter&&) -> TokenWriter& = delete;

  ~TokenWriter() = default;

  /// Reset writer state for encoding another document into the same buffer.
  /// Does not clear the underlying output string.
  auto reset() noexcept -> void {
    depth_ = 0;
    root_written_ = false;
    finished_ = false;
    pending_ = {};
    path_.reversed.clear();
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

 protected:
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
  template <std::size_t, bool, bool>
  friend class ::hosq::json::CompactWriter;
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

}  // namespace hosq::json::detail

namespace hosq::detail {

template <std::size_t MaxDepth>
struct WriterErrorAccess<json::detail::TokenWriter<MaxDepth>> {
  static auto get(const json::detail::TokenWriter<MaxDepth>& writer) noexcept
      -> ErrorState {
    return {writer.error_.code};
  }

  static void report(json::detail::TokenWriter<MaxDepth>& writer,
                     ErrorInfo error) noexcept {
    if (!writer.error_) writer.error_ = error;
  }
};

}  // namespace hosq::detail
