#pragma once

#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

#include <array>
#include <bit>
#include <cstddef>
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
constexpr auto block_flags(const char* data) {
  std::array<std::uint8_t, 16> flags;
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
  for (std::size_t j = 0; j < flags.size(); ++j)
    flags[j] = needs_escape_or_validation<CopyNonAscii>(data[j]);
  return std::bit_cast<std::array<std::uint64_t, 2>>(flags);
}

template <bool CopyNonAscii>
constexpr bool plain_block(const char* data) {
  const auto flags = block_flags<CopyNonAscii>(data);
  return !(flags[0] | flags[1]);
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

#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
inline auto scan_plain_block(const char* input) {
  const auto bytes = vld1q_u8(reinterpret_cast<const std::uint8_t*>(input));
  // Unsigned subtraction maps printable ASCII to [0, 94].
  const auto outside =
      vcgtq_u8(vsubq_u8(bytes, vdupq_n_u8(0x20)), vdupq_n_u8(0x7e - 0x20));
  const auto quoted = vorrq_u8(vceqq_u8(bytes, vdupq_n_u8('"')),
                               vceqq_u8(bytes, vdupq_n_u8('\\')));
  return vorrq_u8(outside, quoted);
}

inline auto copy_record_block(char* output, const char* input) {
  const auto bytes = vld1q_u8(reinterpret_cast<const std::uint8_t*>(input));
  const auto outside =
      vcgtq_u8(vsubq_u8(bytes, vdupq_n_u8(0x20)), vdupq_n_u8(0x7e - 0x20));
  const auto quoted = vorrq_u8(vceqq_u8(bytes, vdupq_n_u8('"')),
                               vceqq_u8(bytes, vdupq_n_u8('\\')));
  vst1q_u8(reinterpret_cast<std::uint8_t*>(output), bytes);
  return vorrq_u8(outside, quoted);
}

inline bool has_special_byte(uint8x16_t flags) { return vmaxvq_u8(flags) != 0; }

inline auto first_special_byte(uint8x16_t flags) -> std::size_t {
  // Each flagged byte is 0xff. Keep one nibble per byte in input order.
  const auto nibbles = vshrn_n_u16(vreinterpretq_u16_u8(flags), 4);
  return std::countr_zero(vget_lane_u64(vreinterpret_u64_u8(nibbles), 0)) / 4;
}
#elif defined(__SSE2__)
inline auto scan_plain_block(const char* input) -> std::uint32_t {
  const auto bytes = _mm_loadu_si128(reinterpret_cast<const __m128i*>(input));
  // Printable ASCII is [0x20, 0x7e]. In signed int8, bytes < 0x20 (includes
  // negative >= 0x80) or == 0x7f need escaping/validation.
  const auto low_or_non_ascii = _mm_cmplt_epi8(bytes, _mm_set1_epi8(0x20));
  const auto del = _mm_cmpeq_epi8(bytes, _mm_set1_epi8(0x7f));
  const auto quote = _mm_cmpeq_epi8(bytes, _mm_set1_epi8('"'));
  const auto slash = _mm_cmpeq_epi8(bytes, _mm_set1_epi8('\\'));
  const auto special = _mm_or_si128(_mm_or_si128(low_or_non_ascii, del),
                                    _mm_or_si128(quote, slash));
  return static_cast<std::uint32_t>(_mm_movemask_epi8(special));
}

inline auto copy_record_block(char* output, const char* input) -> std::uint32_t {
  const auto bytes = _mm_loadu_si128(reinterpret_cast<const __m128i*>(input));
  const auto low_or_non_ascii = _mm_cmplt_epi8(bytes, _mm_set1_epi8(0x20));
  const auto del = _mm_cmpeq_epi8(bytes, _mm_set1_epi8(0x7f));
  const auto quote = _mm_cmpeq_epi8(bytes, _mm_set1_epi8('"'));
  const auto slash = _mm_cmpeq_epi8(bytes, _mm_set1_epi8('\\'));
  const auto special = _mm_or_si128(_mm_or_si128(low_or_non_ascii, del),
                                    _mm_or_si128(quote, slash));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(output), bytes);
  return static_cast<std::uint32_t>(_mm_movemask_epi8(special));
}

inline bool has_special_byte(std::uint32_t flags) { return flags != 0; }

inline auto first_special_byte(std::uint32_t flags) -> std::size_t {
  return static_cast<std::size_t>(std::countr_zero(flags));
}
#else
inline auto scan_plain_block(const char* input) {
  return block_flags<false>(input);
}

inline auto copy_record_block(char* output, const char* input) {
  const auto flags = block_flags<false>(input);
  std::memcpy(output, input, 16);
  return flags;
}

inline bool has_special_byte(std::array<std::uint64_t, 2> flags) {
  return (flags[0] | flags[1]) != 0;
}

inline auto first_special_byte(std::array<std::uint64_t, 2> flags)
    -> std::size_t {
  const auto word = flags[0] ? flags[0] : flags[1];
  const auto zeros = std::endian::native == std::endian::little
                         ? std::countr_zero(word)
                         : std::countl_zero(word);
  return (flags[0] ? 0 : 8) + zeros / 8;
}
#endif

// Fast SIMD scan for the first byte requiring escape or UTF-8 validation.
// When ShortHint is true (e.g. object keys), avoid the horizontal reduction on
// the first 16-byte block since the closing quote almost always lands there.
template <bool ShortHint = false>
inline auto find_plain_prefix_simd(const char* data, std::size_t size) noexcept
    -> std::size_t {
  std::size_t i = 0;
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
  if constexpr (ShortHint) {
    if (size >= 16) {
      const auto flags = scan_plain_block(data);
      const auto nibbles = vshrn_n_u16(vreinterpretq_u16_u8(flags), 4);
      const auto mask = vget_lane_u64(vreinterpret_u64_u8(nibbles), 0);
      if (mask) return static_cast<std::size_t>(std::countr_zero(mask) / 4);
      i = 16;
    }
  }
#endif
  while (size - i >= 16) {
    const auto flags = scan_plain_block(data + i);
    if (has_special_byte(flags)) return i + first_special_byte(flags);
    i += 16;
  }
  while (i < size && !needs_escape_or_validation<false>(
                         static_cast<unsigned char>(data[i]))) {
    ++i;
  }
  return i;
}

// The destination is an uncommitted record window with room for text.size()
// bytes. Store whole blocks, including the one containing the first escape.
// The caller overwrites the suffix after the returned prefix, or discards
// the tentative row on error.
inline auto copy_record_prefix(char* output, std::string_view text)
    -> std::size_t {
  constexpr std::size_t width = 16;
  std::size_t i = 0;
  if (text.size() >= width && (std::endian::native == std::endian::little ||
                               std::endian::native == std::endian::big)) {
    for (;;) {
      const auto flags = copy_record_block(output + i, text.data() + i);
      if (has_special_byte(flags)) return i + first_special_byte(flags);
      i += width;
      if (text.size() - i < width) {
        if (i == text.size()) return i;
        const auto last = text.size() - width;
        const auto tail = copy_record_block(output + last, text.data() + last);
        if (has_special_byte(tail)) return last + first_special_byte(tail);
        return text.size();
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

// The leading byte selected N below. Reject non-canonical encodings,
// surrogate code points and values beyond U+10FFFF before copying.
template <std::size_t N>
inline auto copy_utf8_sequence(char* out, const char* src, std::size_t remaining)
    -> bool {
  if (remaining < N) return false;
  const auto lead = static_cast<unsigned char>(src[0]);
  const auto second = static_cast<unsigned char>(src[1]);
  if ((second & 0xc0) != 0x80) return false;
  if constexpr (N == 2) {
    if (lead < 0xc2) return false;
  } else {
    if ((static_cast<unsigned char>(src[2]) & 0xc0) != 0x80) return false;
    if constexpr (N == 3) {
      if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0))
        return false;
    } else {
      if ((static_cast<unsigned char>(src[3]) & 0xc0) != 0x80 || lead > 0xf4 ||
          (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90))
        return false;
    }
  }
  std::memcpy(out, src, N);
  return true;
}

inline auto copy_escaped_tail(char* out, std::string_view tail, std::size_t room)
    -> char* {
  // A JSON escape occupies at most six bytes. A tight window is retried by
  // the caller before the ordinary encoder takes over.
  if (tail.size() > room / 6) return nullptr;
  for (std::size_t i = 0; i < tail.size();) {
    const auto c = static_cast<unsigned char>(tail[i]);
    if (c >= 0x80) {
      const auto* src = tail.data() + i;
      const auto remaining = tail.size() - i;
      if (c < 0xe0) {
        if (!copy_utf8_sequence<2>(out, src, remaining)) return nullptr;
        i += 2;
        out += 2;
      } else if (c < 0xf0) {
        if (!copy_utf8_sequence<3>(out, src, remaining)) return nullptr;
        i += 3;
        out += 3;
      } else {
        if (!copy_utf8_sequence<4>(out, src, remaining)) return nullptr;
        i += 4;
        out += 4;
      }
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
