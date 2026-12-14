#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/error.hh"
#include "hosq/reader_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::toml::string_codec {

struct Cursor {
  std::string_view input;
  std::size_t pos = 0;
  Token token{};
  bool verbatim = true;
  detail::ErrorInfo failure = detail::ErrorInfo::ok();
};

inline void append_utf8(std::string& text, std::uint32_t code);

// A zero return is a non-short escape. The general parser handles
// Unicode, multiline continuation and precise diagnostics.
constexpr auto short_escape(char c) -> char;

// Shared JSON/TOML sentinels cover the common one-line basic string. Copy
// the original span on plain strings; copy contiguous runs between escapes.
// When output is null, validates and advances the cursor without copying.
// Other TOML escapes, multiline forms and exact diagnostics stay in parse.
// A document reader can accept a slice instead of copying a plain string.
inline auto try_basic_string(Cursor& cursor, std::string* output,
                             std::string_view* slice = nullptr) -> bool;

inline auto try_basic_string(Cursor& cursor, std::string& output) -> bool;

// TOML string syntax shared by tokenization and owned string decoding.
inline auto parse(Cursor& cursor, std::string* decoded = nullptr,
                  bool is_key = false) -> bool;

}  // namespace hosq::toml::string_codec

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::toml::string_codec {

inline void append_utf8(std::string& text, std::uint32_t code) {
  if (code < 0x80)
    text += static_cast<char>(code);
  else if (code < 0x800) {
    text += static_cast<char>(0xc0 | (code >> 6));
    text += static_cast<char>(0x80 | (code & 63));
  } else if (code < 0x10000) {
    text += static_cast<char>(0xe0 | (code >> 12));
    text += static_cast<char>(0x80 | ((code >> 6) & 63));
    text += static_cast<char>(0x80 | (code & 63));
  } else {
    text += static_cast<char>(0xf0 | (code >> 18));
    text += static_cast<char>(0x80 | ((code >> 12) & 63));
    text += static_cast<char>(0x80 | ((code >> 6) & 63));
    text += static_cast<char>(0x80 | (code & 63));
  }
}

constexpr auto short_escape(char c) -> char {
  switch (c) {
    case 'b':
      return '\b';
    case 't':
      return '\t';
    case 'n':
      return '\n';
    case 'f':
      return '\f';
    case 'r':
      return '\r';
    case '"':
      return '"';
    case '\\':
      return '\\';
    default:
      return 0;
  }
}

inline auto try_basic_string(Cursor& cursor, std::string* output,
                             std::string_view* slice) -> bool {
  const auto start = cursor.pos;
  const auto input = cursor.input;
  if (start >= input.size() || input[start] != '"' ||
      input.substr(start, 3) == R"(""")")
    return false;
  auto p = start + 1;
  const auto plain = ::hosq::detail::string_codec::find_plain_utf8_prefix_simd(
      input.data() + p, input.size() - p);
  p += plain;
  if (p == input.size()) return false;
  if (input[p] == '"') {
    if (slice)
      *slice = input.substr(start + 1, plain);
    else if (output)
      output->append(input.data() + start + 1, plain);
    cursor.token = {.offset = start + 1,
                    .length = plain,
                    .type = TokenType::Scalar,
                    .context = 0};
    cursor.pos = p + 1;
    cursor.verbatim = true;
    return true;
  }
  if (!output) {
    bool escaped = false;
    while (p < input.size()) {
      const auto c = static_cast<unsigned char>(input[p++]);
      if (c == '"') {
        cursor.token = {.offset = start + 1,
                        .length = p - start - 2,
                        .type = TokenType::Scalar,
                        .context = 0};
        cursor.pos = p;
        cursor.verbatim = !escaped;
        return true;
      }
      if (c == '\\') {
        if (p == input.size()) return false;
        if (!short_escape(input[p])) return false;
        ++p;
        escaped = true;
        p += ::hosq::detail::string_codec::find_plain_utf8_prefix_simd(
            input.data() + p, input.size() - p);
      } else if (!((c >= 0x20 && c != 0x7f) || c == '\t')) {
        return false;
      }
    }
    return false;
  }
  const auto previous = output->size();
  // Keep below 4 KiB to avoid stack-probe overhead on Darwin while batching
  // appends on long escaped strings.
  std::array<char, 2048> chunk{};
  auto* dst = chunk.data();
  bool escaped = false;
  const auto flush = [&]() -> auto {
    output->append(chunk.data(), static_cast<std::size_t>(dst - chunk.data()));
    dst = chunk.data();
  };
  if (plain > chunk.size()) {
    output->append(input.data() + start + 1, plain);
  } else {
    std::memcpy(dst, input.data() + start + 1, plain);
    dst += plain;
  }
  while (p < input.size()) {
    const auto c = static_cast<unsigned char>(input[p++]);
    if (c == '"') {
      flush();
      cursor.token = {.offset = start + 1,
                      .length = p - start - 2,
                      .type = TokenType::Scalar,
                      .context = 0};
      cursor.pos = p;
      cursor.verbatim = !escaped;
      return true;
    }
    if (dst == chunk.data() + chunk.size()) flush();
    if (c == '\\') {
      if (p == input.size()) break;
      const auto value = short_escape(input[p]);
      if (!value) break;
      ++p;
      *dst++ = value;
      escaped = true;
      auto room = static_cast<std::size_t>(chunk.data() + chunk.size() - dst);
      if (room < 16) {
        flush();
        room = chunk.size();
      }
      const auto avail = std::min(room, input.size() - p);
      if (avail != 0) {
        const auto run =
            ::hosq::detail::string_codec::find_plain_utf8_prefix_simd(
                input.data() + p, avail);
        std::memcpy(dst, input.data() + p, run);
        dst += run;
        p += run;
      }
    } else if ((c >= 0x20 && c != 0x7f) || c == '\t') {
      *dst++ = static_cast<char>(c);
    } else
      break;
  }
  output->resize(previous);
  return false;
}

inline auto try_basic_string(Cursor& cursor, std::string& output) -> bool {
  return try_basic_string(cursor, &output);
}

inline auto parse(Cursor& cursor, std::string* decoded, bool is_key) -> bool {
  auto at = [&](char c) -> auto {
    return cursor.pos < cursor.input.size() && cursor.input[cursor.pos] == c;
  };
  auto fail = [&](ErrorCode code, std::string_view why) -> auto {
    if (cursor.failure.is_ok())
      cursor.failure =
          detail::ErrorInfo{.code = code, .offset = cursor.pos, .detail = why};
    return false;
  };
  auto need = [&](std::size_t count) -> auto {
    return count <= cursor.input.size() - cursor.pos ||
           fail(ErrorCode::unexpected_eof, "truncated value");
  };
  if (!at('"') && !at('\''))
    return fail(ErrorCode::type_mismatch, "expected TOML string");
  cursor.verbatim = true;
  const char quote = cursor.input[cursor.pos++];
  const bool multiline =
      cursor.input.substr(cursor.pos, 2) == std::string(2, quote);
  if (multiline && is_key)
    return fail(ErrorCode::invalid_token, "multiline TOML keys are forbidden");
  if (multiline) {
    cursor.pos += 2;
    if (at('\r')) {
      ++cursor.pos;
      if (!at('\n'))
        return fail(ErrorCode::invalid_token, "bare TOML carriage return");
      ++cursor.pos;
    } else if (at('\n'))
      ++cursor.pos;
  }
  const auto start = cursor.pos;
  while (cursor.pos < cursor.input.size()) {
    if (at(quote)) {
      const auto quotes = cursor.pos;
      while (at(quote)) ++cursor.pos;
      const auto n = cursor.pos - quotes;
      if (!multiline) {
        cursor.pos = quotes + 1;
        cursor.token = {.offset = start,
                        .length = quotes - start,
                        .type = TokenType::Scalar,
                        .context = 0};
        return true;
      }
      if (n >= 3) {
        if (n > 5)
          return fail(ErrorCode::invalid_token, "too many closing TOML quotes");
        if (decoded) decoded->append(n - 3, quote);
        cursor.token = {.offset = start,
                        .length = quotes - start + n - 3,
                        .type = TokenType::Scalar,
                        .context = 0};
        return true;
      }
      if (decoded) decoded->append(n, quote);
      continue;
    }
    const unsigned c = static_cast<unsigned char>(cursor.input[cursor.pos++]);
    if ((c < 0x20 && c != '\t' && !(multiline && (c == '\n' || c == '\r'))) ||
        c == 0x7f)
      return fail(ErrorCode::invalid_token, "control byte in TOML string");
    if (c == '\r') {
      cursor.verbatim = false;
      if (!at('\n'))
        return fail(ErrorCode::invalid_token, "bare TOML carriage return");
      ++cursor.pos;
      if (decoded) *decoded += '\n';
      continue;
    }
    if (quote == '"' && c == '\\') {
      cursor.verbatim = false;
      if (!need(1)) return false;
      const auto escape_start = cursor.pos;
      if (multiline) {
        while (at(' ') || at('\t')) ++cursor.pos;
        if (at('\r') || at('\n')) {
          if (at('\r')) {
            ++cursor.pos;
            if (!at('\n'))
              return fail(ErrorCode::invalid_escape,
                          "invalid TOML line continuation");
          }
          ++cursor.pos;
          // Trim whitespace, but comments are string content here.
          while (cursor.pos < cursor.input.size()) {
            if (at(' ') || at('\t') || at('\n'))
              ++cursor.pos;
            else if (at('\r')) {
              ++cursor.pos;
              if (!at('\n'))
                return fail(ErrorCode::invalid_escape,
                            "invalid TOML line continuation");
              ++cursor.pos;
            } else
              break;
          }
          continue;
        }
        cursor.pos = escape_start;
      }
      const char escape = cursor.input[cursor.pos++];
      if (escape == 'u' || escape == 'U') {
        const unsigned count = escape == 'u' ? 4 : 8;
        if (!need(count)) return false;
        std::uint32_t code = 0;
        for (unsigned i = 0; i < count; ++i) {
          const char h = cursor.input[cursor.pos++];
          unsigned v{};
          if (h >= '0' && h <= '9')
            v = h - '0';
          else if (h >= 'a' && h <= 'f')
            v = h - 'a' + 10;
          else if (h >= 'A' && h <= 'F')
            v = h - 'A' + 10;
          else
            return fail(ErrorCode::invalid_escape,
                        "invalid TOML Unicode escape");
          code = (code << 4) | v;
        }
        if (code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
          return fail(ErrorCode::invalid_escape, "invalid Unicode scalar");
        if (decoded) append_utf8(*decoded, code);
      } else {
        const auto value = short_escape(escape);
        if (!value)
          return fail(ErrorCode::invalid_escape, "invalid TOML escape");
        if (decoded) *decoded += value;
      }
    } else if (decoded)
      *decoded += static_cast<char>(c);
  }
  return fail(ErrorCode::unexpected_eof, "unterminated TOML string");
}

}  // namespace hosq::toml::string_codec
