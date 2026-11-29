#pragma once

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "hosq/context.hh"
#include "hosq/json/scalar_codec.hh"
#include "hosq/pipeline/scan.hh"

namespace hosq::json::detail {
struct ValueRange {
  std::size_t offset;
  std::size_t length;
  TokenType type;
  std::uint8_t context;
};

// Plain ASCII bodies need no UTF-8 decoding or escape expansion.
inline auto plain_dom_string(std::string_view value) -> bool {
  for (unsigned char c : value)
    if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') return false;
  return true;
}

// Consumes the current value, leaving its final token current. The caller owns
// document-end validation and the lifetime of the source bytes.
template <ReaderConcept R, class Visitor>
auto visit_validated_value(R& reader, typename R::state_type& state,
                           Visitor&& visitor, std::size_t max_depth = 128)
    -> bool {
  if (::hosq::detail::reader_error(reader, state)) return false;
  struct Frame {
    Frame() = default;
    Frame(Frame&&) = default;
    Token begin;
    std::size_t index = 0;
    // Most objects have few keys. Reuse the per-depth storage for siblings
    // and promote larger objects to hashing without changing error order.
    std::vector<std::string> small;
    std::unordered_set<std::string> wide;
    std::string_view name{};
    bool key = true;

    auto add_key(std::string_view text) -> bool {
      constexpr std::size_t linear_limit = 8;
      if (small.size() < linear_limit) {
        if (std::find(small.begin(), small.end(), text) != small.end())
          return false;
        name = small.emplace_back(text);
        return true;
      }
      if (wide.empty()) wide.insert(small.begin(), small.end());
      auto [it, inserted] = wide.emplace(text);
      name = *it;
      return inserted;
    }
  };
  std::vector<Frame> stack;
  std::size_t depth = 0;
  auto fail = [&](ErrorCode code, std::size_t offset, std::string_view why) {
    ::hosq::detail::report_reader_error(reader, state, {code, offset, why});
    return false;
  };
  auto resolve = [&]() {
    DecodeContext<void, R, TryPhase::first> ctx(reader, state);
    if constexpr (requires { ext::ScanScalar<R>::resolved(ctx); })
      (void)ext::ScanScalar<R>::resolved(ctx);
    else
      (void)ext::ScanScalar<R>{}(ctx);
    return !::hosq::detail::reader_error(reader, state);
  };
  auto completed = [&](ValueRange range) {
    visitor(std::span<const Frame>{stack.data(), depth}, range);
    if (depth) {
      auto& parent = stack[depth - 1];
      parent.key = true;
      ++parent.index;
    }
  };
  for (;;) {
    auto token = reader.current_token(state);
    if (depth && stack[depth - 1].begin.type == TokenType::ObjectBegin &&
        stack[depth - 1].key && token.type != TokenType::ObjectEnd) {
      if (token.type != TokenType::Scalar ||
          token.context != static_cast<std::uint8_t>(JsonTokenContext::string))
        return fail(ErrorCode::unexpected_token, token.offset,
                    "expected JSON object key string");
      if (!resolve()) return false;
      token = reader.current_token(state);
      const auto raw = reader.input(state).as_string_view().substr(token.offset,
                                                                   token.length);
      std::string key;
      auto name = raw;
      if (!plain_dom_string(raw)) {
        if (!string_codec::unescape_json_string(raw, key))
          return fail(ErrorCode::invalid_escape, token.offset,
                      "invalid JSON key string");
        name = key;
      }
      auto& frame = stack[depth - 1];
      if (!frame.add_key(name))
        return fail(ErrorCode::duplicate_member, token.offset,
                    "duplicate JSON object key");
      frame.key = false;
      if (!reader.next_token(state)) return false;
      continue;
    }
    if (token.type == TokenType::ObjectEnd ||
        token.type == TokenType::ArrayEnd) {
      if (!depth ||
          (token.type == TokenType::ObjectEnd) !=
              (stack[depth - 1].begin.type == TokenType::ObjectBegin) ||
          (token.type == TokenType::ObjectEnd && !stack[depth - 1].key))
        return fail(ErrorCode::unexpected_token, token.offset,
                    "unexpected JSON container end");
      auto& frame = stack[--depth];
      const auto begin = frame.begin;
      frame.small.clear();
      frame.wide.clear();
      frame.name = {};
      frame.index = 0;
      completed({begin.offset, token.offset + token.length - begin.offset,
                 begin.type, begin.context});
      if (!depth) return true;
    } else {
      if (token.type == TokenType::ObjectBegin ||
          token.type == TokenType::ArrayBegin) {
        if (depth >= max_depth)
          return fail(ErrorCode::depth_limit_exceeded, token.offset,
                      "JSON subtree container depth limit");
        if (depth == stack.size()) stack.emplace_back();
        stack[depth++].begin = token;
      } else if (token.type == TokenType::Scalar) {
        if (!resolve()) return false;
        token = reader.current_token(state);
        const auto raw = reader.input(state).as_string_view().substr(
            token.offset, token.length);
        auto range =
            ValueRange{token.offset, token.length, token.type, token.context};
        if (token.context ==
            static_cast<std::uint8_t>(JsonTokenContext::string)) {
          std::string decoded;
          if (!plain_dom_string(raw) &&
              !string_codec::unescape_json_string(raw, decoded))
            return fail(ErrorCode::invalid_escape, token.offset,
                        "invalid JSON string");
          --range.offset;
          range.length += 2;
        } else if (token.context !=
                       static_cast<std::uint8_t>(JsonTokenContext::literal) ||
                   (raw != "true" && raw != "false" && raw != "null" &&
                    !valid_number(raw))) {
          const bool numeric =
              !raw.empty() &&
              (raw.front() == '-' || (raw.front() >= '0' && raw.front() <= '9'));
          return fail(
              numeric ? ErrorCode::invalid_number : ErrorCode::invalid_token,
              token.offset, "invalid JSON literal");
        }
        completed(range);
        if (!depth) return true;
      } else {
        return fail(ErrorCode::unexpected_token, token.offset,
                    "expected JSON value");
      }
    }
    if (!reader.next_token(state)) return false;
  }
}

template <bool TrackPath, ReaderConcept R, class Visitor>
auto validate_value(R& reader, typename R::state_type& state, Visitor&& visitor,
                    std::size_t max_depth = 128) -> bool {
  ErrorPath path;
  return visit_validated_value(
      reader, state,
      [&](auto parents, ValueRange range) {
        if constexpr (TrackPath) {
          path.clear();
          for (const auto& parent : parents) {
            path.push_back(parent.begin.type == TokenType::ObjectBegin
                               ? PathSegment::field(parent.name)
                               : PathSegment::element(parent.index));
          }
        }
        visitor(path, range);
      },
      max_depth);
}
}  // namespace hosq::json::detail
