#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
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
  return string_codec::copyable_prefix<false>(value) == value.size();
}

template <class State>
concept FastDomReaderState = requires(State& s) {
  s.begin;
  s.pos;
  s.end;
  s.current;
  s.expect;
  s.ctx_size;
  std::size(s.ctx_stack);
};

template <FastDomReaderState State>
auto subtree_depth_limit(const State& state, std::size_t limit) -> std::size_t {
  // The opening token already occupies one reader frame.
  const std::size_t cap = std::size(state.ctx_stack);
  if (state.ctx_size == 0) return limit;
  if (state.ctx_size > cap) return 0;
  return std::min(limit, cap - state.ctx_size + 1);
}

inline auto dom_is_ws(char c) noexcept -> bool {
  return c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

inline auto dom_is_delim(char c) noexcept -> bool {
  const auto u = static_cast<unsigned char>(c);
  return u <= ' ' || c == ',' || c == '}' || c == ']' || c == ':';
}

inline auto dom_skip_ws(const char*& p, const char* end) noexcept -> bool {
  if (p < end && static_cast<unsigned char>(*p) > ' ') return true;
  while (p < end && dom_is_ws(*p)) ++p;
  return p < end;
}

inline constexpr auto dom_plain_char = [] {
  std::array<std::uint8_t, 256> t{};
  for (unsigned c = 0x20; c < 0x7f; ++c) t[c] = 1;
  t['"'] = 0;
  t['\\'] = 0;
  return t;
}();

template <bool ShortHint = false>
inline auto dom_scan_string(const char*& p, const char* end,
                            std::string_view& raw, bool& plain) noexcept
    -> ErrorCode {
  const char* const start = p;
  if constexpr (ShortHint) {
    const char* const limit = p + std::min<std::ptrdiff_t>(end - p, 12);
    while (p < limit && dom_plain_char[static_cast<unsigned char>(*p)]) ++p;
    if (p < end && *p == '"') {
      raw = std::string_view(start, static_cast<std::size_t>(p - start));
      plain = true;
      ++p;
      return ErrorCode::ok;
    }
  }
  const auto prefix = string_codec::find_plain_prefix_simd<ShortHint>(
      p, static_cast<std::size_t>(end - p));
  p += prefix;
  if (p < end && *p == '"') {
    raw = std::string_view(start, static_cast<std::size_t>(p - start));
    plain = true;
    ++p;
    return ErrorCode::ok;
  }
  if (p == end) return ErrorCode::unexpected_eof;
  if (static_cast<unsigned char>(*p) < 0x20) return ErrorCode::invalid_escape;
  plain = false;
  while (p < end) {
    if (*p == '"') {
      raw = std::string_view(start, static_cast<std::size_t>(p - start));
      ++p;
      return ErrorCode::ok;
    }
    if (*p == '\\') {
      if (end - p < 2) return ErrorCode::unexpected_eof;
      p += 2;
    } else {
      ++p;
    }
  }
  return ErrorCode::unexpected_eof;
}

inline auto dom_scan_number(const char*& p, const char* end) noexcept -> bool {
  if (p < end && *p == '-') ++p;
  if (p == end) return false;
  if (*p == '0') {
    ++p;
  } else if (*p >= '1' && *p <= '9') {
    ++p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9) ++p;
  } else {
    return false;
  }
  if (p < end && *p == '.') {
    ++p;
    const char* const d = p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9) ++p;
    if (p == d) return false;
  }
  if (p < end && (*p == 'e' || *p == 'E')) {
    ++p;
    if (p < end && (*p == '+' || *p == '-')) ++p;
    const char* const d = p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9) ++p;
    if (p == d) return false;
  }
  return p == end || dom_is_delim(*p);
}

template <bool AllowDuplicateKeys = false, ReaderConcept R, class Visitor>
  requires FastDomReaderState<typename R::state_type>
auto visit_validated_fast(R& reader, typename R::state_type& state,
                          Visitor&& visitor, std::size_t max_depth) -> bool {
  constexpr auto kStrCtx = static_cast<std::uint8_t>(JsonTokenContext::string);
  constexpr auto kLitCtx = static_cast<std::uint8_t>(JsonTokenContext::literal);
  constexpr auto kNoneCtx = static_cast<std::uint8_t>(JsonTokenContext::none);
  const char* const begin = state.begin;
  const char* const end = state.end;
  auto fail = [&](ErrorCode code, std::size_t offset, std::string_view why) {
    ::hosq::detail::report_reader_error(reader, state, {code, offset, why});
    return false;
  };
  struct WideState {
    std::deque<std::string> escaped_backing;
    std::unordered_set<std::string_view> wide;
  };
  struct Frame {
    Frame() = default;
    Frame(Frame&&) = default;
    Frame& operator=(Frame&&) = default;
    Token begin{};
    std::size_t index = 0;
    std::array<std::string_view, 8> small{};
    std::uint8_t small_size = 0;
    std::unique_ptr<WideState> extra;
    std::string_view name{};
    std::size_t name_offset = 0;
    bool name_escaped = false;

    auto add_key(std::string_view text, std::size_t raw_offset, bool escaped)
        -> bool {
      if constexpr (AllowDuplicateKeys) {
        if (escaped) {
          if (!extra) extra = std::make_unique<WideState>();
          text = extra->escaped_backing.emplace_back(text);
        }
        name = text;
        name_offset = raw_offset;
        name_escaped = escaped;
        return true;
      }
      constexpr std::uint8_t linear_limit = 8;
      if (small_size < linear_limit) {
        for (std::uint8_t i = 0; i < small_size; ++i) {
          if (small[i] == text) return false;
        }
        if (escaped) {
          if (!extra) extra = std::make_unique<WideState>();
          text = extra->escaped_backing.emplace_back(text);
        }
        small[small_size++] = text;
        name = text;
        name_offset = raw_offset;
        name_escaped = escaped;
        return true;
      }
      if (!extra) extra = std::make_unique<WideState>();
      if (extra->wide.empty()) {
        extra->wide.reserve(16);
        for (std::uint8_t i = 0; i < small_size; ++i)
          extra->wide.insert(small[i]);
      }
      if (extra->wide.find(text) != extra->wide.end()) return false;
      if (escaped) {
        text = extra->escaped_backing.emplace_back(text);
      }
      extra->wide.insert(text);
      name = text;
      name_offset = raw_offset;
      name_escaped = escaped;
      return true;
    }

    auto reset() noexcept -> void {
      small_size = 0;
      if (extra) {
        if (!extra->wide.empty()) extra->wide.clear();
        if (!extra->escaped_backing.empty()) extra->escaped_backing.clear();
      }
      name = {};
      name_offset = 0;
      name_escaped = false;
      index = 0;
    }
  };

  constexpr std::size_t inline_capacity = 16;
  std::array<Frame, inline_capacity> inline_stack{};
  std::vector<Frame> heap_stack;
  Frame* stack_data = inline_stack.data();
  std::size_t depth = 0;
  std::string scratch;

  auto push_frame = [&](Token tok) {
    if (depth < inline_capacity && heap_stack.empty()) {
      inline_stack[depth++].begin = tok;
      return;
    }
    if (heap_stack.empty()) {
      heap_stack.reserve(inline_capacity * 2);
      for (std::size_t i = 0; i < depth; ++i)
        heap_stack.push_back(std::move(inline_stack[i]));
    }
    if (depth == heap_stack.size()) heap_stack.emplace_back();
    heap_stack[depth++].begin = tok;
    stack_data = heap_stack.data();
  };

  auto completed = [&](ValueRange range) {
    visitor(std::span<const Frame>{stack_data, depth}, range);
    if (depth) ++stack_data[depth - 1].index;
  };

  // Validate the already-tokenized root value directly from state.current.
  const Token root_tok = state.current;
  const char* p = state.pos;
  if (root_tok.type == TokenType::Scalar) {
    const char* const content = begin + root_tok.offset;
    if (root_tok.context == kStrCtx) {
      p = content;
      std::string_view raw;
      bool plain = false;
      const auto ec = dom_scan_string<true>(p, end, raw, plain);
      if (ec != ErrorCode::ok)
        return fail(ec,
                    ec == ErrorCode::unexpected_eof
                        ? static_cast<std::size_t>(end - begin)
                        : root_tok.offset,
                    "invalid JSON string");
      if (!plain && !string_codec::unescape_json_string(raw, scratch))
        return fail(ErrorCode::invalid_escape, root_tok.offset,
                    "invalid JSON string");
      state.current = {root_tok.offset, raw.size(), TokenType::Scalar, kStrCtx};
      state.pos = p;
      completed(
          {root_tok.offset - 1, raw.size() + 2, TokenType::Scalar, kStrCtx});
      return true;
    }
    if (root_tok.context == kLitCtx) {
      p = content;
      bool ok = false;
      if (p < end) {
        if (*p == '-' || (*p >= '0' && *p <= '9')) {
          ok = dom_scan_number(p, end);
        } else if (*p == 't' && end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
                   (p + 4 == end || dom_is_delim(p[4]))) {
          p += 4;
          ok = true;
        } else if (*p == 'f' && end - p >= 5 &&
                   std::memcmp(p, "false", 5) == 0 &&
                   (p + 5 == end || dom_is_delim(p[5]))) {
          p += 5;
          ok = true;
        } else if (*p == 'n' && end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
                   (p + 4 == end || dom_is_delim(p[4]))) {
          p += 4;
          ok = true;
        }
      }
      if (!ok) {
        const bool numeric =
            content < end &&
            (*content == '-' || (*content >= '0' && *content <= '9'));
        return fail(
            numeric ? ErrorCode::invalid_number : ErrorCode::invalid_token,
            root_tok.offset, "invalid JSON literal");
      }
      const auto len = static_cast<std::size_t>(p - content);
      state.current = {root_tok.offset, len, TokenType::Scalar, kLitCtx};
      state.pos = p;
      completed({root_tok.offset, len, TokenType::Scalar, kLitCtx});
      return true;
    }
    return fail(ErrorCode::invalid_token, root_tok.offset,
                "invalid JSON literal");
  }
  if (root_tok.type != TokenType::ObjectBegin &&
      root_tok.type != TokenType::ArrayBegin) {
    return fail(ErrorCode::unexpected_token, root_tok.offset,
                "expected JSON value");
  }
  max_depth = subtree_depth_limit(state, max_depth);
  if (max_depth == 0)
    return fail(ErrorCode::depth_limit_exceeded, root_tok.offset,
                "JSON subtree container depth limit");
  push_frame(root_tok);

  // Main tight cursor loop for nested containers and values.
  bool after_value = false;
  for (;;) {
    auto& parent = stack_data[depth - 1];
    const bool in_obj = parent.begin.type == TokenType::ObjectBegin;

    if (after_value) {
      if (!dom_skip_ws(p, end))
        return fail(ErrorCode::unexpected_eof,
                    static_cast<std::size_t>(p - begin),
                    "expected comma or container end");
      if (*p == ',') {
        ++p;
        after_value = false;
        if (!dom_skip_ws(p, end))
          return fail(ErrorCode::unexpected_eof,
                      static_cast<std::size_t>(p - begin),
                      "expected JSON value");
      } else if (*p == (in_obj ? '}' : ']')) {
        const auto close_off = static_cast<std::size_t>(p - begin);
        ++p;
        const Token begin_tok = parent.begin;
        parent.reset();
        --depth;
        completed({begin_tok.offset, close_off + 1 - begin_tok.offset,
                   begin_tok.type, begin_tok.context});
        if (depth == 0) {
          state.pos = p;
          if (state.ctx_size > 0) --state.ctx_size;
          state.expect = decltype(state.expect)::comma_delimiter;
          state.current = {close_off, 1,
                           in_obj ? TokenType::ObjectEnd : TokenType::ArrayEnd,
                           kNoneCtx};
          return true;
        }
        after_value = true;
        continue;
      } else {
        return fail(ErrorCode::unexpected_token,
                    static_cast<std::size_t>(p - begin),
                    "expected comma or container end");
      }
    } else {
      if (!dom_skip_ws(p, end))
        return fail(ErrorCode::unexpected_eof,
                    static_cast<std::size_t>(p - begin),
                    "expected JSON value or container end");
      if (*p == (in_obj ? '}' : ']')) {
        const auto close_off = static_cast<std::size_t>(p - begin);
        ++p;
        const Token begin_tok = parent.begin;
        parent.reset();
        --depth;
        completed({begin_tok.offset, close_off + 1 - begin_tok.offset,
                   begin_tok.type, begin_tok.context});
        if (depth == 0) {
          state.pos = p;
          if (state.ctx_size > 0) --state.ctx_size;
          state.expect = decltype(state.expect)::comma_delimiter;
          state.current = {close_off, 1,
                           in_obj ? TokenType::ObjectEnd : TokenType::ArrayEnd,
                           kNoneCtx};
          return true;
        }
        after_value = true;
        continue;
      }
    }

    if (in_obj) {
      if (*p != '"')
        return fail(ErrorCode::unexpected_token,
                    static_cast<std::size_t>(p - begin),
                    "expected JSON object key string");
      ++p;
      const auto key_off = static_cast<std::size_t>(p - begin);
      std::string_view raw;
      bool plain = false;
      const auto ec = dom_scan_string<true>(p, end, raw, plain);
      if (ec != ErrorCode::ok)
        return fail(ec,
                    ec == ErrorCode::unexpected_eof
                        ? static_cast<std::size_t>(end - begin)
                        : key_off,
                    "invalid JSON key string");
      std::string_view key_name = raw;
      if (!plain) {
        if (!string_codec::unescape_json_string(raw, scratch))
          return fail(ErrorCode::invalid_escape, key_off,
                      "invalid JSON key string");
        key_name = scratch;
      }
      if (!parent.add_key(key_name, key_off, !plain))
        return fail(ErrorCode::duplicate_member, key_off,
                    "duplicate JSON object key");
      if (!dom_skip_ws(p, end))
        return fail(ErrorCode::unexpected_eof,
                    static_cast<std::size_t>(p - begin),
                    "expected ':' after object key");
      if (*p != ':')
        return fail(ErrorCode::unexpected_token,
                    static_cast<std::size_t>(p - begin),
                    "expected ':' after object key");
      ++p;
      if (!dom_skip_ws(p, end))
        return fail(ErrorCode::unexpected_eof,
                    static_cast<std::size_t>(p - begin), "expected JSON value");
    }

    // Parse value at p.
    const char c = *p;
    if (c == '"') {
      const auto quote_off = static_cast<std::size_t>(p - begin);
      ++p;
      std::string_view raw;
      bool plain = false;
      const auto ec = dom_scan_string<true>(p, end, raw, plain);
      if (ec != ErrorCode::ok)
        return fail(ec,
                    ec == ErrorCode::unexpected_eof
                        ? static_cast<std::size_t>(end - begin)
                        : quote_off + 1,
                    "invalid JSON string");
      if (!plain && !string_codec::unescape_json_string(raw, scratch))
        return fail(ErrorCode::invalid_escape, quote_off + 1,
                    "invalid JSON string");
      completed({quote_off, raw.size() + 2, TokenType::Scalar, kStrCtx});
      after_value = true;
    } else if (c == '-' || (c >= '0' && c <= '9')) {
      const char* const start = p;
      const auto off = static_cast<std::size_t>(start - begin);
      if (!dom_scan_number(p, end))
        return fail(ErrorCode::invalid_number, off, "invalid JSON literal");
      completed({off, static_cast<std::size_t>(p - start), TokenType::Scalar,
                 kLitCtx});
      after_value = true;
    } else if (c == '{' || c == '[') {
      const auto off = static_cast<std::size_t>(p - begin);
      if (depth >= max_depth)
        return fail(ErrorCode::depth_limit_exceeded, off,
                    "JSON subtree container depth limit");
      push_frame({off, 1,
                  c == '{' ? TokenType::ObjectBegin : TokenType::ArrayBegin,
                  kNoneCtx});
      ++p;
      after_value = false;
    } else if (c == 't' && end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
               (p + 4 == end || dom_is_delim(p[4]))) {
      completed(
          {static_cast<std::size_t>(p - begin), 4, TokenType::Scalar, kLitCtx});
      p += 4;
      after_value = true;
    } else if (c == 'f' && end - p >= 5 && std::memcmp(p, "false", 5) == 0 &&
               (p + 5 == end || dom_is_delim(p[5]))) {
      completed(
          {static_cast<std::size_t>(p - begin), 5, TokenType::Scalar, kLitCtx});
      p += 5;
      after_value = true;
    } else if (c == 'n' && end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
               (p + 4 == end || dom_is_delim(p[4]))) {
      completed(
          {static_cast<std::size_t>(p - begin), 4, TokenType::Scalar, kLitCtx});
      p += 4;
      after_value = true;
    } else {
      const auto off = static_cast<std::size_t>(p - begin);
      return fail((c == 't' || c == 'f' || c == 'n')
                      ? ErrorCode::invalid_token
                      : ErrorCode::unexpected_token,
                  off, "expected JSON value");
    }
  }
}

// Consumes the current value, leaving its final token current. The caller owns
// document-end validation and the lifetime of the source bytes.
template <bool AllowDuplicateKeys = false, ReaderConcept R, class Visitor>
auto visit_validated_value(R& reader, typename R::state_type& state,
                           Visitor&& visitor, std::size_t max_depth = 128)
    -> bool {
  if (::hosq::detail::reader_error(reader, state)) return false;
  if constexpr (FastDomReaderState<typename R::state_type>) {
    return visit_validated_fast<AllowDuplicateKeys>(
        reader, state, std::forward<Visitor>(visitor), max_depth);
  }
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
