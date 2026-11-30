#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "hosq/detail/utf8.hh"

namespace hosq::json::string_codec {
// Before validation, stop at non-ASCII as well. After validation, UTF-8
// bytes can be copied verbatim along with ordinary ASCII.
template <bool CopyNonAscii>
constexpr bool needs_escape_or_validation(unsigned char c) {
  return (c < 0x20) | (CopyNonAscii ? c == 0x7f : c >= 0x7f) | (c == '"') |
         (c == '\\');
}

template <bool CopyNonAscii>
constexpr bool plain_block(const char* data) {
  std::array<std::uint8_t, 16> flags;
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
  for (std::size_t j = 0; j < flags.size(); ++j)
    flags[j] = needs_escape_or_validation<CopyNonAscii>(data[j]);
  const auto words = std::bit_cast<std::array<std::uint64_t, 2>>(flags);
  return !(words[0] | words[1]);
}

template <bool CopyNonAscii>
constexpr auto copyable_prefix(std::string_view text) -> std::size_t {
  constexpr auto special = needs_escape_or_validation<CopyNonAscii>;
  if (!text.empty() && special(text.front())) return 0;
  std::size_t i = 0;
  constexpr std::size_t width = 16;
  for (; text.size() - i >= width; i += width) {
    if (!plain_block<CopyNonAscii>(text.data() + i)) break;
  }
  while (i < text.size() && !special(text[i])) ++i;
  return i;
}

// ASCII control characters and quotes require escaping but are valid UTF-8.
inline bool valid_string_tail(std::string_view tail) {
  while (tail.size() >= 16) {
    std::array<std::uint64_t, 2> words;
    std::memcpy(words.data(), tail.data(), 16);
    if ((words[0] | words[1]) & 0x8080808080808080ULL) break;
    tail.remove_prefix(16);
  }
  return ::hosq::detail::invalid_utf8_offset(tail) == tail.size();
}

// The caller provides room for the unescaped input. Each successful block
// is both validated and copied. Overlap the last block for short ASCII tails.
inline auto copy_plain_prefix(char* output, std::string_view text)
    -> std::size_t {
  constexpr std::size_t width = 16;
  std::size_t i = 0;
  if (text.size() >= width) {
    for (;;) {
      if (!plain_block<false>(text.data() + i)) break;
      std::memcpy(output + i, text.data() + i, width);
      i += width;
      if (i == text.size()) return i;
      if (text.size() - i < width) {
        const auto tail = text.size() - width;
        if (plain_block<false>(text.data() + tail)) {
          std::memcpy(output + tail, text.data() + tail, width);
          return text.size();
        }
        break;
      }
    }
  }
  while (i < text.size() && !needs_escape_or_validation<false>(text[i])) {
    output[i] = text[i];
    ++i;
  }
  return i;
}

// Return the number of bytes written for a byte requiring JSON escaping.
inline auto write_escape(char* out, unsigned char c) -> std::size_t {
  static constexpr auto short_escape = [] {
    std::array<char, 128> table{};
    table['"'] = '"';
    table['\\'] = '\\';
    table['\b'] = 'b';
    table['\t'] = 't';
    table['\n'] = 'n';
    table['\f'] = 'f';
    table['\r'] = 'r';
    return table;
  }();
  out[0] = '\\';
  if (const char code = short_escape[c]) {
    out[1] = code;
    return 2;
  }
  constexpr char hex[] = "0123456789abcdef";
  out[1] = 'u';
  out[2] = '0';
  out[3] = '0';
  out[4] = hex[c >> 4];
  out[5] = hex[c & 15];
  return 6;
}

inline auto append_escaped_body(std::string& out, std::string_view value)
    -> void {
  while (!value.empty()) {
    const auto count = copyable_prefix<true>(value);
    out.append(value.substr(0, count));
    value.remove_prefix(count);
    if (value.empty()) break;
    char escape[6];
    const auto n =
        write_escape(escape, static_cast<unsigned char>(value.front()));
    out.append(escape, n);
    value.remove_prefix(1);
  }
}

inline auto copy_escaped_tail(char* out, std::string_view tail, std::size_t room)
    -> char* {
  // A JSON escape occupies at most six bytes. A tight window is retried by
  // the caller before the ordinary encoder takes over.
  if (tail.size() > room / 6) return nullptr;
  for (std::size_t i = 0; i < tail.size();) {
    const auto c = static_cast<unsigned char>(tail[i]);
    if (c >= 0x80) {
      const auto width = static_cast<std::size_t>(std::countl_one(c));
      if (width < 2 || width > 4 || width > tail.size() - i) return nullptr;
      const auto sequence = tail.substr(i, width);
      if (::hosq::detail::invalid_utf8_offset(sequence) != width) return nullptr;
      std::memcpy(out, sequence.data(), width);
      out += width;
      i += width;
    } else {
      if (needs_escape_or_validation<true>(c))
        out += write_escape(out, c);
      else
        *out++ = static_cast<char>(c);
      ++i;
    }
  }
  return out;
}

inline void append_text_utf8(std::string& out, std::uint32_t code) {
  if (code < 0x80)
    out += static_cast<char>(code);
  else if (code < 0x800) {
    out += static_cast<char>(0xc0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 63));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xe0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 63));
    out += static_cast<char>(0x80 | (code & 63));
  } else {
    out += static_cast<char>(0xf0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 63));
    out += static_cast<char>(0x80 | ((code >> 6) & 63));
    out += static_cast<char>(0x80 | (code & 63));
  }
}

/// Strictly resolves one JSON string body, including UTF-16 surrogate pairs.
inline auto unescape_json_string(std::string_view body, std::string& out)
    -> bool {
  out.clear();
  auto fail = [&]() {
    out.clear();
    return false;
  };
  auto hex4 = [&](std::size_t& pos, std::uint32_t& code) {
    if (body.size() - pos < 4) return false;
    code = 0;
    for (unsigned j = 0; j < 4; ++j) {
      const char c = body[pos++];
      const unsigned digit = c >= '0' && c <= '9'   ? c - '0'
                             : c >= 'a' && c <= 'f' ? c - 'a' + 10
                             : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                    : 16;
      if (digit == 16) return false;
      code = (code << 4) | digit;
    }
    return true;
  };
  for (std::size_t i = 0; i < body.size();) {
    const unsigned char c = static_cast<unsigned char>(body[i++]);
    if (c < 0x20 || c == '"') return fail();
    if (c != '\\') {
      out += static_cast<char>(c);
      continue;
    }
    if (i == body.size()) return fail();
    const char escape = body[i++];
    if (escape != 'u') {
      const auto index = std::string_view("\"\\/bfnrt").find(escape);
      if (index == std::string_view::npos) return fail();
      out += std::string_view("\"\\/\b\f\n\r\t")[index];
      continue;
    }
    std::uint32_t code;
    if (!hex4(i, code)) return fail();
    if (code >= 0xd800 && code <= 0xdbff) {
      if (body.size() - i < 6 || body[i] != '\\' || body[i + 1] != 'u')
        return fail();
      i += 2;
      std::uint32_t low;
      if (!hex4(i, low) || low < 0xdc00 || low > 0xdfff) return fail();
      code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
    } else if (code >= 0xdc00 && code <= 0xdfff)
      return fail();
    append_text_utf8(out, code);
  }
  if (hosq::detail::invalid_utf8_offset(out) != out.size()) return fail();
  return true;
}
}  // namespace hosq::json::string_codec
