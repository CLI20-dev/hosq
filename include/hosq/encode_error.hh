#pragma once

#include <string>
#include <string_view>

#include "hosq/error.hh"

namespace hosq {

enum class MappingKeyDisplay { ordinal, name };

/// Render a single ASCII line from structural locations and the error code.
/// Dynamic key names can contain private data. Showing them is opt-in.
[[nodiscard]] inline auto format_encode_error(const Error& error,
                                              MappingKeyDisplay keys = MappingKeyDisplay::ordinal)
    -> std::string {
  std::string result = "$";
  for (const auto& part : error.path) {
    if (part.has_name && (part.kind == PathSegmentKind::field || keys == MappingKeyDisplay::name)) {
      result += "[\"";
      for (unsigned char c : part.name) {
        if (c < 0x20 || c >= 0x7f) {
          constexpr std::string_view hex = "0123456789abcdef";
          result += "\\x";
          result += hex[c >> 4];
          result += hex[c & 15];
        } else {
          if (c == '"' || c == '\\') result += '\\';
          result += static_cast<char>(c);
        }
      }
      result += "\"]";
    } else {
      result += part.kind == PathSegmentKind::key ? "[key " : "[";
      result += std::to_string(part.index);
      result += ']';
    }
  }
  result += ": ";
  result += to_string(error.code);
  return result;
}

}  // namespace hosq
