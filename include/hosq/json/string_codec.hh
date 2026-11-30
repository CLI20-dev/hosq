#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include "hosq/detail/utf8.hh"

namespace hosq::json::string_codec {
// Before validation, stop at non-ASCII as well. After validation, UTF-8
// bytes can be copied verbatim along with ordinary ASCII.
template <bool CopyNonAscii>
constexpr auto copyable_prefix(std::string_view text) -> std::size_t {
  auto special = [](unsigned char c) {
    return (c < 0x20) | (CopyNonAscii ? c == 0x7f : c >= 0x7f) | (c == '"') |
           (c == '\\');
  };
  if (!text.empty() && special(text.front())) return 0;
  std::size_t i = 0;
  constexpr std::size_t width = 16;
  for (; text.size() - i >= width; i += width) {
    std::array<std::uint8_t, width> flags;
#if defined(__clang__)
// Keep the byte comparisons together so Clang can vectorize the block.
#pragma clang loop unroll(disable)
#endif
    for (std::size_t j = 0; j < width; ++j)
      flags[j] = static_cast<std::uint8_t>(special(text[i + j]));
    const auto words = std::bit_cast<std::array<std::uint64_t, 2>>(flags);
    if (words[0] | words[1]) break;
  }
  while (i < text.size() && !special(text[i])) ++i;
  return i;
}

inline auto append_escaped_body(std::string& out, std::string_view value)
    -> void {
  constexpr char hex[] = "0123456789abcdef";
  while (!value.empty()) {
    const auto count = copyable_prefix<true>(value);
    if (count) {
      out.append(value.substr(0, count));
      value.remove_prefix(count);
      if (value.empty()) break;
    }
    const auto c = static_cast<unsigned char>(value.front());
    value.remove_prefix(1);
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\r':
        out += "\\r";
        break;
      default:
        out += "\\u00";
        out += hex[c >> 4];
        out += hex[c & 15];
    }
  }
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
