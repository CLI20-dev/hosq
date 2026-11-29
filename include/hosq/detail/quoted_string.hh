#pragma once

#include <string>
#include <string_view>

namespace hosq::detail {
inline auto escaped_string_body(std::string_view value) -> std::string {
  constexpr char hex[] = "0123456789abcdef";
  std::string out;
  for (unsigned char c : value) {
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
        if (c < 0x20 || c == 0x7f) {
          out += "\\u00";
          out += hex[c >> 4];
          out += hex[c & 15];
        } else
          out += static_cast<char>(c);
    }
  }
  return out;
}

// JSON and TOML basic strings share these escapes. Escaping DEL also keeps
// the result valid in TOML 1.0, which forbids a literal U+007F.
inline auto quoted_string(std::string_view input) -> std::string {
  return "\"" + escaped_string_body(input) + "\"";
}
}  // namespace hosq::detail
