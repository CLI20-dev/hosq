#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "hosq/captured_value.hh"
#include "hosq/error.hh"
#include "hosq/json/detail/replay_value.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/reader_base.hh"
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

  auto write_captured(const CapturedValue& value) -> bool {
    if (value.format() != Format::json)
      return fail_bool(ErrorCode::unsupported_type, "expected captured JSON");
    return detail::replay_value<SimpleReader>(value.bytes(), *this);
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
    if (pending_.quoted) {
      output_.push_back('"');
    }
    if (pending_.role == PendingRole::key) {
      output_.push_back(':');
      frame().expecting_key = false;
    } else {
      after_value();
    }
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
  template <class>
  friend struct ::hosq::detail::WriterErrorAccess;

  enum class FrameKind : std::uint8_t {
    object,
    array,
  };

  struct Frame {
    FrameKind kind;
    std::size_t count = 0;
    bool expecting_key = false;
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
      if (current.count != 0) {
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
    if (frame().count != 0) {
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
    if (current.kind == FrameKind::array) {
      ++current.count;
      return;
    }
    current.expecting_key = true;
    ++current.count;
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
        .count = 0,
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
    if (is_key) {
      if (!is_string) [[unlikely]] {
        return fail(ErrorCode::invalid_token,
                    "object key scalar must be a string");
      }
      if (!before_key()) [[unlikely]] {
        return {};
      }
    } else {
      if (!before_value()) [[unlikely]] {
        return {};
      }
    }
    if (is_string) {
      output_.push_back('"');
    }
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

  std::array<Frame, MaxDepth> stack_{};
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
  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

}  // namespace hosq
