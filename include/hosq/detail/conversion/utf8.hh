#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "hosq/detail/byte_data.hh"
#include "hosq/detail/compiler.hh"

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#elif HOSQ_X86_AVX2_AVAILABLE
#include <immintrin.h>
#endif

namespace hosq::detail {

// Three nibble-indexed masks for invalid adjacent byte combinations.
constexpr auto utf8_pair_tables() noexcept {
  constexpr std::uint8_t missing = 1;
  constexpr std::uint8_t unexpected = 2;
  constexpr std::uint8_t e0_low = 4;
  constexpr std::uint8_t surrogate = 8;
  constexpr std::uint8_t f4_high = 16;
  constexpr std::uint8_t c0_c1 = 32;
  constexpr std::uint8_t f0_low = 64;
  constexpr std::uint8_t both = 128;

  return []() -> auto {
    std::array<std::array<std::uint8_t, 16>, 3> t{};
    for (unsigned n = 0; n < 16; ++n) {
      // Previous high nibble: ASCII, continuation, or a lead.
      t[0][n] = n < 8 ? unexpected : n < 12 ? both : missing;
      if (n == 12) t[0][n] |= c0_c1;
      if (n == 14) t[0][n] |= e0_low | surrogate;
      if (n == 15) t[0][n] |= f4_high | f0_low;
      // Previous low nibble: distinguish C0/C1, E0/ED, F0/F4 and F5..FF.
      t[1][n] = missing | unexpected | both;
      if (n == 0) t[1][n] |= e0_low;
      if (n == 13) t[1][n] |= surrogate;
      if (n >= 4) t[1][n] |= f4_high;
      if (n <= 1) t[1][n] |= c0_c1;
      if (n == 0 || n >= 5) t[1][n] |= f0_low;
      // Current continuation nibble imposes the exceptional lead's bounds.
      t[2][n] = missing;
      if (n >= 8 && n < 12) {
        t[2][n] = unexpected | both | c0_c1;
        t[2][n] |= n <= 9 ? e0_low : surrogate;
        t[2][n] |= n == 8 ? f0_low : f4_high;
      }
    }
    return t;
  }();
}

#if (defined(__aarch64__) && defined(__ARM_NEON)) || HOSQ_X86_AVX2_AVAILABLE
// The leader class fixes the number of following continuation bytes. Some
// leaders also constrain the first continuation (overlongs, surrogates and
// U+10FFFF). The Cartesian product of these intervals contains only valid
// UTF-8.
template <bool PlainText>
struct Utf8Intervals {
  std::array<std::uint8_t, 16> low{}, span{};
  std::size_t stride = 0;

  explicit Utf8Intervals(const std::uint8_t* src) noexcept {
    // Unused overlapping lanes impose no requirement. The next block
    // overwrites them; callers must publish only the returned prefix.
    span.fill(255);
    auto put = [&](unsigned low_byte, unsigned high_byte) -> auto {
      low[stride] = static_cast<std::uint8_t>(low_byte);
      span[stride++] = static_cast<std::uint8_t>(high_byte - low_byte);
    };
    while (stride < 16) {
      const unsigned x = src[stride];
      if (x < 128) {
        if constexpr (PlainText) {
          if (x < 0x20 || x == '"' || x == '\\' || x == 0x7f) {
            stride = 0;
            return;
          }
          if (x < 0x22)
            put(0x20, 0x21);
          else if (x < 0x5c)
            put(0x23, 0x5b);
          else
            put(0x5d, 0x7e);
        } else {
          put(0, 127);
        }
        continue;
      }
      const unsigned n = x < 0xc2    ? 0
                         : x < 0xe0  ? 2
                         : x < 0xf0  ? 3
                         : x <= 0xf4 ? 4
                                     : 0;
      if (!n) {
        stride = 0;
        return;
      }
      if (stride + n > 16) break;
      unsigned lo2 = 0x80, hi2 = 0xbf;
      if (n == 2)
        put(0xc2, 0xdf);
      else if (x == 0xe0) {
        put(0xe0, 0xec);
        lo2 = 0xa0;
      } else if (x <= 0xec)
        put(0xe1, 0xec);
      else if (x == 0xed) {
        put(0xe1, 0xef);
        hi2 = 0x9f;
      } else if (x <= 0xef)
        put(0xee, 0xef);
      else if (x == 0xf0) {
        put(0xf0, 0xf3);
        lo2 = 0x90;
      } else if (x <= 0xf3)
        put(0xf1, 0xf3);
      else {
        put(0xf1, 0xf4);
        hi2 = 0x8f;
      }
      put(lo2, hi2);
      for (unsigned i = 2; i < n; ++i) put(0x80, 0xbf);
    }
  }
};
#endif
#if defined(__aarch64__) && defined(__ARM_NEON)
// YAML forbids C0 control bytes other than TAB, LF, CR, plus DEL (0x7f).
inline auto yaml_ctrl(uint8x16_t x) -> uint8x16_t {
  constexpr uint8x16_t allowed_ws = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                     0xff, 0xff, 0xff, '\t', '\n', 0xff,
                                     0xff, '\r', 0xff, 0xff};
  const auto ws =
      vceqq_u8(x, vqtbl1q_u8(allowed_ws, vandq_u8(x, vdupq_n_u8(15))));
  const auto bad_c0 = vbicq_u8(vcltq_u8(x, vdupq_n_u8(0x20)), ws);
  return vorrq_u8(bad_c0, vceqq_u8(x, vdupq_n_u8(0x7f)));
}

// For each adjacent pair (p,x), intersect masks indexed by p's high and
// low nibbles and x's high nibble. Each bit describes a disallowed pair,
// except `both`, which must match the need for a 3rd or 4th continuation.
template <bool Copy = false, bool PlainText = false, bool YamlControl = false>
inline auto valid_utf8_blocks(std::string_view input,
                              char* output = nullptr) noexcept -> bool {
  constexpr auto tables = utf8_pair_tables();
  const auto prev_hi = vld1q_u8(tables[0].data());
  const auto prev_lo = vld1q_u8(tables[1].data());
  const auto cur_hi = vld1q_u8(tables[2].data());
  auto prev = vdupq_n_u8(0), errors = prev;
  // These bytes require escaping even when the UTF-8 sequence is valid.
  const auto text_special = [](uint8x16_t x) -> auto {
    // Quote, backslash and DEL have distinct low nibbles. A zero
    // sentinel in other lanes is already covered by the control check.
    constexpr uint8x16_t escapes = {0, 0, '"', 0, 0,    0, 0, 0,
                                    0, 0, 0,   0, '\\', 0, 0, 0x7f};
    const auto candidates = vqtbl1q_u8(escapes, vandq_u8(x, vdupq_n_u8(15)));
    return vorrq_u8(vcltq_u8(x, vdupq_n_u8(0x20)), vceqq_u8(x, candidates));
  };
  const auto check = [&](uint8x16_t x, uint8x16_t p1, uint8x16_t p2,
                         uint8x16_t p3) -> auto {
    const auto pair =
        vandq_u8(vqtbl1q_u8(prev_hi, vshrq_n_u8(p1, 4)),
                 vandq_u8(vqtbl1q_u8(prev_lo, vandq_u8(p1, vdupq_n_u8(15))),
                          vqtbl1q_u8(cur_hi, vshrq_n_u8(x, 4))));
    const auto more =
        vorrq_u8(vcgeq_u8(p2, vdupq_n_u8(0xe0)), vcgeq_u8(p3, vdupq_n_u8(0xf0)));
    errors = vorrq_u8(errors, veorq_u8(pair, vandq_u8(more, vdupq_n_u8(0x80))));
  };
  // The first block and the zero-padded tail use register history.
  const auto adjacent = [&](uint8x16_t x) -> auto {
    check(x, vextq_u8(prev, x, 15), vextq_u8(prev, x, 14),
          vextq_u8(prev, x, 13));
  };
  // Both source and destination spans cover input.size() bytes (at least 16).
  const auto* begin = ::hosq::detail::byte_data(input.data());
  const auto first = vld1q_u8(begin);
  if constexpr (Copy) vst1q_u8(::hosq::detail::byte_data(output), first);
  adjacent(first);
  if constexpr (PlainText) errors = vorrq_u8(errors, text_special(first));
  if constexpr (YamlControl) errors = vorrq_u8(errors, yaml_ctrl(first));
  prev = first;
  const std::size_t aligned_end = input.size() - input.size() % 16;
  std::size_t i = 16;
  if constexpr (!Copy && YamlControl) {
    // Fast-skip 64-byte ASCII windows without running UTF-8 table lookups.
    const auto v20 = vdupq_n_u8(0x20);
    while (i + 64 <= aligned_end) {
      const auto a = vld1q_u8(begin + i);
      const auto b = vld1q_u8(begin + i + 16);
      const auto c = vld1q_u8(begin + i + 32);
      const auto d = vld1q_u8(begin + i + 48);
      const auto all_or = vorrq_u8(vorrq_u8(a, b), vorrq_u8(c, d));
      if (vmaxvq_u8(vorrq_u8(all_or, prev)) < 0x80) {
        const auto m0 = vmaxq_u8(vsubq_u8(a, v20), vsubq_u8(b, v20));
        const auto m1 = vmaxq_u8(vsubq_u8(c, v20), vsubq_u8(d, v20));
        if (vmaxvq_u8(vmaxq_u8(m0, m1)) > 0x5e) {
          errors =
              vorrq_u8(errors, vorrq_u8(vorrq_u8(yaml_ctrl(a), yaml_ctrl(b)),
                                        vorrq_u8(yaml_ctrl(c), yaml_ctrl(d))));
        }
        prev = d;
        i += 64;
        continue;
      }
      check(a, vld1q_u8(begin + i - 1), vld1q_u8(begin + i - 2),
            vld1q_u8(begin + i - 3));
      check(b, vld1q_u8(begin + i + 15), vld1q_u8(begin + i + 14),
            vld1q_u8(begin + i + 13));
      check(c, vld1q_u8(begin + i + 31), vld1q_u8(begin + i + 30),
            vld1q_u8(begin + i + 29));
      check(d, vld1q_u8(begin + i + 47), vld1q_u8(begin + i + 46),
            vld1q_u8(begin + i + 45));
      errors = vorrq_u8(errors, vorrq_u8(vorrq_u8(yaml_ctrl(a), yaml_ctrl(b)),
                                         vorrq_u8(yaml_ctrl(c), yaml_ctrl(d))));
      prev = d;
      i += 64;
    }
  }
  // Each interior window, including its three preceding bytes, lies within
  // the original span. Staggered loads remove a loop-carried shift chain.
  for (; i + 32 <= aligned_end; i += 32) {
    const auto b0 = vld1q_u8(begin + i);
    const auto b1 = vld1q_u8(begin + i + 16);
    if constexpr (Copy) {
      vst1q_u8(::hosq::detail::byte_data(output + i), b0);
      vst1q_u8(::hosq::detail::byte_data(output + i + 16), b1);
    }
    check(b0, vld1q_u8(begin + i - 1), vld1q_u8(begin + i - 2),
          vld1q_u8(begin + i - 3));
    check(b1, vld1q_u8(begin + i + 15), vld1q_u8(begin + i + 14),
          vld1q_u8(begin + i + 13));
    if constexpr (PlainText)
      errors = vorrq_u8(errors, vorrq_u8(text_special(b0), text_special(b1)));
    if constexpr (YamlControl)
      errors = vorrq_u8(errors, vorrq_u8(yaml_ctrl(b0), yaml_ctrl(b1)));
    prev = b1;
  }
  for (; i < aligned_end; i += 16) {
    const auto block = vld1q_u8(begin + i);
    if constexpr (Copy) vst1q_u8(::hosq::detail::byte_data(output + i), block);
    check(block, vld1q_u8(begin + i - 1), vld1q_u8(begin + i - 2),
          vld1q_u8(begin + i - 3));
    if constexpr (PlainText) errors = vorrq_u8(errors, text_special(block));
    if constexpr (YamlControl) errors = vorrq_u8(errors, yaml_ctrl(block));
    prev = block;
  }
  const auto tail = input.size() % 16;
  // An overlapping load, shifted with a byte lookup, avoids staging the
  // final partial block and appends an ASCII sentinel for truncated sequences.
  const uint8x16_t lanes = {0, 1, 2,  3,  4,  5,  6,  7,
                            8, 9, 10, 11, 12, 13, 14, 15};
  const auto last = vld1q_u8(begin + input.size() - 16);
  if constexpr (Copy)
    vst1q_u8(::hosq::detail::byte_data(output + input.size() - 16), last);
  if constexpr (PlainText) errors = vorrq_u8(errors, text_special(last));
  if constexpr (YamlControl) errors = vorrq_u8(errors, yaml_ctrl(last));
  adjacent(vqtbl1q_u8(
      last, vaddq_u8(lanes, vdupq_n_u8(static_cast<std::uint8_t>(16 - tail)))));
  return vmaxvq_u8(errors) == 0;
}

template <bool CheckUtf8 = true>
inline auto valid_yaml_utf8_simd(std::string_view input) noexcept -> bool {
  if (input.size() < 16) return false;
  if constexpr (CheckUtf8) return valid_utf8_blocks<false, false, true>(input);
  const auto* p = ::hosq::detail::byte_data(input.data());
  const auto* last = p + input.size() - 16;
  auto errors = yaml_ctrl(vld1q_u8(last));
  for (; p < last; p += 16) errors = vorrq_u8(errors, yaml_ctrl(vld1q_u8(p)));
  return vmaxvq_u8(errors) == 0;
}

// Check every byte against locally inferred UTF-8 ranges, never against
// literal input bytes. A block outside the ranges may still be valid; return
// the last certified character boundary so the general validator can resume.
template <bool PlainText = false>
[[gnu::noinline]] inline auto copy_utf8_interval_prefix(std::string_view in,
                                                        char* out) noexcept
    -> std::size_t {
  const auto* s = ::hosq::detail::byte_data(in.data());
  if (in.size() < 128) return 0;
  uint8_t high = 0;
  for (unsigned j = 0; j < 16; ++j) high |= s[j];
  if (high < 128) return 0;
  // A partial character at lane 16 is excluded; the next block starts
  // at its lead byte. Avoid constructing bounds for irregular text.
  size_t guess = 16;
  while (guess > 12 && (s[guess] & 0xc0) == 0x80) --guess;
  uint8_t changed = 0;
  for (unsigned j = 0; j < 16; ++j) changed |= s[j] ^ s[j + guess];
  if (changed & 0xc0) return 0;
  const Utf8Intervals<PlainText> desc(s);
  const auto k = desc.stride;
  if (!k) return 0;
  const auto scan = [&]<std::size_t K>(std::size_t step)
                        HOSQ_ALWAYS_INLINE_ATTR -> auto {
    if constexpr (K) step = K;
    std::size_t i = 0;
    for (; in.size() - i >= 3 * step + 16; i += 4 * step) {
      std::array<std::uint8_t, 16> a{}, b{}, c{}, d{};
      std::memcpy(a.data(), s + i, 16);
      std::memcpy(b.data(), s + i + step, 16);
      std::memcpy(c.data(), s + i + 2 * step, 16);
      std::memcpy(d.data(), s + i + 3 * step, 16);
      std::uint8_t mismatch = 0;
      for (std::size_t lane = 0; lane < 16; ++lane) {
        const auto lo = desc.low[lane];
        const auto delta = [lo](std::uint8_t x) -> auto {
          return static_cast<std::uint8_t>(x - lo);
        };
        const auto ab = std::max(delta(a[lane]), delta(b[lane]));
        const auto cd = std::max(delta(c[lane]), delta(d[lane]));
        mismatch |=
            static_cast<std::uint8_t>(std::max(ab, cd) > desc.span[lane]);
      }
      if (mismatch) break;
      auto* dest = out + i;
      std::memcpy(dest, a.data(), 16);
      std::memcpy(dest + step, b.data(), 16);
      std::memcpy(dest + 2 * step, c.data(), 16);
      std::memcpy(dest + 3 * step, d.data(), 16);
    }
    return i;
  };
  const auto i = k == 16 ? scan.template operator()<16>(16)
                         : scan.template operator()<0>(k);
  return i;
}

// Return only complete, validated characters. A different width (or a bad
// byte) leaves the entire unverified block for the general UTF-8 scanner.
template <bool Json>
inline auto regular_utf8_prefix(std::string_view input) noexcept -> std::size_t {
  if (input.size() < 256) return 0;
  using V = uint8x16_t;
  const auto* const begin = byte_data(input.data());
  const auto* const end = begin + input.size();
  auto p = begin;
  const auto byte = [](std::uint8_t x) -> V { return vdupq_n_u8(x); };
  const auto continuation = [&](V x) -> V {
    return vceqq_u8(vshrq_n_u8(x, 6), byte(2));
  };

  if (*p >= 0xe0) {
    // Deinterleave adjacent code points. All lanes must have the same
    // width, including the restricted second byte after E0, ED, F0 or F4.
    const auto scan = [&]<unsigned Width>() -> void {
      constexpr bool three = Width == 3;
      constexpr unsigned stride = 16 * Width;
      for (; end - p >= stride; p += stride) {
        using Group = std::conditional_t<three, uint8x16x3_t, uint8x16x4_t>;
        const auto group = [&]() -> Group {
          if constexpr (three)
            return vld3q_u8(p);
          else
            return vld4q_u8(p);
        }();
        const V lead = group.val[0], second = group.val[1];
        auto ok = vandq_u8(continuation(second), continuation(group.val[2]));
        if constexpr (!three) ok = vandq_u8(ok, continuation(group.val[3]));
        const V delta = vsubq_u8(lead, byte(three ? 0xe0 : 0xf0));
        ok = vandq_u8(ok, vcleq_u8(delta, byte(three ? 15 : 4)));
        const V forbidden = vbslq_u8(vcgeq_u8(second, byte(three ? 0xa0 : 0x90)),
                                     vceqq_u8(delta, byte(three ? 13 : 4)),
                                     vceqq_u8(delta, byte(0)));
        if (vminvq_u8(vbicq_u8(ok, forbidden)) == 0) break;
      }
    };
    if (*p < 0xf0)
      scan.template operator()<3>();
    else
      scan.template operator()<4>();
    return p - begin;
  }

  // ASCII and two-byte characters. Each lead requires exactly one
  // continuation. A one-byte lookahead checks pairs across vector edges.
  if (*p < 0xc2) return 0;
  constexpr V special{0xc0, 0xc1, '"', 0, 0,    0, 0, 0,
                      0,    0,    0,   0, '\\', 0, 0, 0x7f};
  for (; end - p > 128; p += 128) {
    V errors = byte(0), high = byte(0), low = byte(255);
    for (unsigned i = 0; i < 128; i += 16) {
      const V x = vld1q_u8(p + i);
      const V next = vld1q_u8(p + i + 1);
      const V lead = vcgeq_u8(x, byte(0xc0));
      errors = vorrq_u8(errors, veorq_u8(lead, continuation(next)));
      if constexpr (Json) {
        // C0 and C1 share no low nibble with the JSON delimiters.
        const V match = vqtbl1q_u8(special, vandq_u8(x, byte(15)));
        errors = vorrq_u8(errors, vceqq_u8(x, match));
        low = vminq_u8(low, x);
      } else {
        errors = vorrq_u8(errors, vceqq_u8(vshrq_n_u8(x, 1), byte(0x60)));
      }
      high = vmaxq_u8(high, x);
    }
    if constexpr (Json) errors = vorrq_u8(errors, vcltq_u8(low, byte(32)));
    if (vmaxvq_u8(vorrq_u8(errors, high)) >= 0xe0) break;
  }
  // Include the validated lookahead when the last lane was a lead.
  if (p != begin && p[-1] >= 0xc0) ++p;
  return p - begin;
}

// Validate unescaped text, optionally copying it into the writer's window.
// Return a character-aligned prefix so the caller can resume at the
// first block with an escape, a control byte, or malformed UTF-8.
// Input is at least 128 bytes. An output buffer must not overlap it.
template <bool Copy>
inline auto plain_utf8_prefix(std::string_view input, char* out) noexcept
    -> std::size_t {
  if constexpr (!Copy) {
    if (const auto n = regular_utf8_prefix<true>(input)) return n;
  }
  using V = uint8x16_t;
  const auto* const d = ::hosq::detail::byte_data(input.data());
  const auto* p = d;
  const auto* const end = d + input.size();
  V error = vdupq_n_u8(0), extra = error;

  // Select exceptional lead bytes and the three ASCII singleton escapes
  // from intersecting high/low nibble masks. For F5..FF, the F0 and F4
  // restrictions together forbid all continuation bytes.
  constexpr std::uint8_t c01 = 1;
  constexpr std::uint8_t e0 = 2;
  constexpr std::uint8_t ed = 4;
  constexpr std::uint8_t f0 = 8;
  constexpr std::uint8_t f4 = 16;
  constexpr std::uint8_t quote = 32;
  constexpr std::uint8_t slash = 64;
  constexpr std::uint8_t del = 128;
  constexpr std::uint8_t escape = quote | slash | del;

  constexpr V hi{0, 0, quote, 0, 0,   slash, 0,       del,
                 0, 0, 0,     0, c01, 0,     e0 | ed, f0 | f4};
  constexpr auto table = []() -> auto {
    std::array<std::uint8_t, 16> a{};
    for (unsigned i = 0; i < 16; ++i) {
      if (i <= 1) a[i] |= c01;
      if (i == 0) a[i] |= e0;
      if (i == 13) a[i] |= ed;
      if (i == 0 || i >= 5) a[i] |= f0;
      if (i >= 4) a[i] |= f4;
      if (i == 2) a[i] |= quote;
      if (i == 12) a[i] |= slash;
      if (i == 15) a[i] |= del;
    }
    return a;
  }();
  constexpr V next{escape,
                   escape,
                   escape,
                   escape,
                   escape,
                   escape,
                   escape,
                   escape,
                   escape | c01 | e0 | f0,
                   escape | c01 | e0 | f4,
                   escape | c01 | ed | f4,
                   escape | c01 | ed | f4,
                   escape,
                   escape,
                   escape,
                   escape};
  const V lo = vld1q_u8(table.data());
  auto check_structure = [&](V x, V p1, V p2, V p3) -> auto {
    const auto need = vorrq_u8(
        vcgeq_u8(p1, vdupq_n_u8(192)),
        vorrq_u8(vcgeq_u8(p2, vdupq_n_u8(224)), vcgeq_u8(p3, vdupq_n_u8(240))));
    error = vorrq_u8(error,
                     veorq_u8(need, vceqq_u8(vshrq_n_u8(x, 6), vdupq_n_u8(2))));
  };
  const auto classify = [&](V x) -> auto {
    return vandq_u8(vqtbl1q_u8(hi, vshrq_n_u8(x, 4)),
                    vqtbl1q_u8(lo, vandq_u8(x, vdupq_n_u8(15))));
  };
  const auto test_next = [&](V flags, V nextblock) -> auto {
    extra = vorrq_u8(
        extra, vandq_u8(flags, vqtbl1q_u8(next, vshrq_n_u8(nextblock, 4))));
  };
  auto full = [&](const std::uint8_t* at, V x, V p1, V p2, V p3, V nx) -> auto {
    check_structure(x, p1, p2, p3);
    error = vorrq_u8(error, vcltq_u8(x, vdupq_n_u8(32)));
    test_next(classify(x), nx);
    if constexpr (Copy) vst1q_u8(::hosq::detail::byte_data(out + (at - d)), x);
  };
  // Even if a malformed lead is followed by ASCII instead of its required
  // continuation, the replay must include that lead; inspecting only *at
  // would incorrectly publish a truncated prefix.
  const auto restart = [&](const std::uint8_t* at) -> std::size_t {
    if (at == d) return 0;
    auto lead = at - 1;
    while (lead != d && at - lead < 4 && (*lead & 0xc0) == 0x80) --lead;
    auto n = *lead >= 0xf0 ? 4 : *lead >= 0xe0 ? 3 : *lead >= 0xc0 ? 2 : 1;
    return (at - lead < n ? lead : at) - d;
  };
  const auto z = vdupq_n_u8(0), first = vld1q_u8(p);
  full(p, first, vextq_u8(z, first, 15), vextq_u8(z, first, 14),
       vextq_u8(z, first, 13), vld1q_u8(p + 1));
  if (vmaxvq_u8(vorrq_u8(error, extra))) return 0;
  p += 16;
  for (; end - p > 64; p += 64) {
    // A completed block has no pending errors. The overlapping loads below
    // carry UTF-8 history, so the reader can start independent accumulators.
    if constexpr (!Copy) error = extra = z;
    const V x0 = vld1q_u8(p), x1 = vld1q_u8(p + 16), x2 = vld1q_u8(p + 32),
            x3 = vld1q_u8(p + 48);
    const auto take = [&](std::size_t off, V x) -> auto {
      auto at = p + off;
      check_structure(x, vld1q_u8(at - 1), vld1q_u8(at - 2), vld1q_u8(at - 3));
      if constexpr (Copy) vst1q_u8(::hosq::detail::byte_data(out + (at - d)), x);
      return classify(x);
    };
    V s0 = take(0, x0), s1 = take(16, x1), s2 = take(32, x2), s3 = take(48, x3);
    auto mn = vminq_u8(vminq_u8(x0, x1), vminq_u8(x2, x3));
    const auto controls = vcltq_u8(mn, vdupq_n_u8(32));
    const auto any = vorrq_u8(vorrq_u8(s0, s1), vorrq_u8(s2, s3));
    if (vmaxvq_u8(vorrq_u8(any, vorrq_u8(controls, error)))) {
      test_next(s0, vextq_u8(x0, x1, 1));
      test_next(s1, vextq_u8(x1, x2, 1));
      test_next(s2, vextq_u8(x2, x3, 1));
      test_next(s3, vld1q_u8(p + 49));
      if (vmaxvq_u8(vorrq_u8(controls, vorrq_u8(error, extra)))) {
        if constexpr (Copy) return restart(p);
#if defined(__AARCH64EL__)
        // Only trust the stop position if all UTF-8 checks succeeded.
        // Each matching byte contributes four bits in little-endian order.
        const auto bad = vorrq_u8(error, vbicq_u8(extra, vdupq_n_u8(escape)));
        if (!vmaxvq_u8(bad)) {
          const auto stops = [](V x, V flags) -> V {
            return vorrq_u8(vcltq_u8(x, vdupq_n_u8(32)),
                            vtstq_u8(flags, vdupq_n_u8(escape)));
          };
          const auto offset = [&](std::size_t off, V mask) -> std::size_t {
            const auto bits = vshrn_n_u16(vreinterpretq_u16_u8(mask), 4);
            const auto word = vget_lane_u64(vreinterpret_u64_u8(bits), 0);
            return (p - d) + off + std::countr_zero(word) / 4;
          };
          if (const V a = stops(x0, s0); vmaxvq_u8(a)) return offset(0, a);
          if (const V b = stops(x1, s1); vmaxvq_u8(b)) return offset(16, b);
          if (const V c = stops(x2, s2); vmaxvq_u8(c)) return offset(32, c);
          return offset(48, stops(x3, s3));
        }
#endif
        // A bad sequence may precede or follow a quote. Replay in order.
        error = extra = z;
        break;
      }
    }
  }
  for (; end - p > 16; p += 16) {
    full(p, vld1q_u8(p), vld1q_u8(p - 1), vld1q_u8(p - 2), vld1q_u8(p - 3),
         vld1q_u8(p + 1));
    if (vmaxvq_u8(vorrq_u8(error, extra))) return restart(p);
  }
  p = end - 16;
  const auto x = vld1q_u8(p);
  full(p, x, vld1q_u8(p - 1), vld1q_u8(p - 2), vld1q_u8(p - 3),
       vextq_u8(x, z, 1));
  const bool truncated = end[-1] >= 192 || end[-2] >= 224 || end[-3] >= 240;
  return truncated || vmaxvq_u8(vorrq_u8(error, extra)) ? restart(p)
                                                        : input.size();
}

inline auto copy_plain_utf8_prefix(std::string_view input, char* out) noexcept
    -> std::size_t {
  return plain_utf8_prefix<true>(input, out);
}

inline auto valid_binary_owned_utf8(std::string_view input) -> bool;

// The destination is freshly allocated and does not overlap the input.
// A verified ASCII prefix can be copied without carrying UTF-8 state forward.
inline auto copy_valid_long_binary_utf8(std::string_view input,
                                        char* output) noexcept -> bool {
  std::size_t i = 0;
  // Keep at least a full 16-byte block for the validator below.
  for (; input.size() - i >= 80; i += 64) {
    const auto* src = ::hosq::detail::byte_data(input.data() + i);
    const auto a = vld1q_u8(src);
    const auto b = vld1q_u8(src + 16);
    const auto c = vld1q_u8(src + 32);
    const auto d = vld1q_u8(src + 48);
    if (vmaxvq_u8(vorrq_u8(vorrq_u8(a, b), vorrq_u8(c, d))) >= 128) break;
    auto* dst = ::hosq::detail::byte_data(output + i);
    vst1q_u8(dst, a);
    vst1q_u8(dst + 16, b);
    vst1q_u8(dst + 32, c);
    vst1q_u8(dst + 48, d);
  }
  if (input.size() - i >= 128)
    i += copy_utf8_interval_prefix(
        std::string_view(input.data() + i, input.size() - i), output + i);
  const auto tail = std::string_view(input.data() + i, input.size() - i);
  if (tail.empty()) return true;
  if (tail.size() < 16) {
    if (!valid_binary_owned_utf8(tail)) return false;
    std::memcpy(output + i, tail.data(), tail.size());
    return true;
  }
  return valid_utf8_blocks<true>(tail, output + i);
}
#endif
#if HOSQ_X86_AVX2_AVAILABLE
namespace x86_avx2 {

// Helper ops with explicit target("avx2") so non-AVX2 translation units
// can compile AVX2 kernels cleanly for runtime dispatch.
HOSQ_TARGET_AVX2 HOSQ_ALWAYS_INLINE auto load16(const void* ptr) noexcept
    -> __m128i {
  return _mm_loadu_si128(static_cast<const __m128i_u*>(ptr));
}

HOSQ_TARGET_AVX2 HOSQ_ALWAYS_INLINE auto load32(const void* ptr) noexcept
    -> __m256i {
  return _mm256_loadu_si256(static_cast<const __m256i_u*>(ptr));
}

HOSQ_TARGET_AVX2 HOSQ_ALWAYS_INLINE auto utf8_check_block(
    __m256i x, __m256i p1, __m256i p2, __m256i p3, __m256i prev_hi32,
    __m256i prev_lo32, __m256i cur_hi32, __m256i nibble32,
    __m256i high32) noexcept -> __m256i {
  const auto p1_hi = _mm256_and_si256(_mm256_srli_epi16(p1, 4), nibble32);
  const auto x_hi = _mm256_and_si256(_mm256_srli_epi16(x, 4), nibble32);
  const auto pair = _mm256_and_si256(
      _mm256_shuffle_epi8(prev_hi32, p1_hi),
      _mm256_and_si256(
          _mm256_shuffle_epi8(prev_lo32, _mm256_and_si256(p1, nibble32)),
          _mm256_shuffle_epi8(cur_hi32, x_hi)));
  const auto v = _mm256_or_si256(_mm256_subs_epu8(p2, _mm256_set1_epi8(-33)),
                                 _mm256_subs_epu8(p3, _mm256_set1_epi8(-17)));
  const auto more_bit =
      _mm256_andnot_si256(_mm256_cmpeq_epi8(v, _mm256_setzero_si256()), high32);
  return _mm256_xor_si256(pair, more_bit);
}

HOSQ_TARGET_AVX2 HOSQ_ALWAYS_INLINE auto yaml_ctrl_block(
    __m256i x, __m256i zero, __m256i v20, __m256i v7f, __m256i vtab, __m256i vlf,
    __m256i vcr) noexcept -> __m256i {
  const auto is_c0 =
      _mm256_andnot_si256(_mm256_cmpgt_epi8(zero, x), _mm256_cmpgt_epi8(v20, x));
  const auto allowed = _mm256_or_si256(
      _mm256_cmpeq_epi8(x, vlf),
      _mm256_or_si256(_mm256_cmpeq_epi8(x, vcr), _mm256_cmpeq_epi8(x, vtab)));
  return _mm256_or_si256(_mm256_andnot_si256(allowed, is_c0),
                         _mm256_cmpeq_epi8(x, v7f));
}

HOSQ_TARGET_AVX2 HOSQ_ALWAYS_INLINE auto text_special_block(
    __m256i x, __m256i zero, __m256i v20, __m256i v7f, __m256i vquote,
    __m256i vbslash) noexcept -> __m256i {
  const auto is_c0 =
      _mm256_andnot_si256(_mm256_cmpgt_epi8(zero, x), _mm256_cmpgt_epi8(v20, x));
  const auto q_or_b = _mm256_or_si256(_mm256_cmpeq_epi8(x, vquote),
                                      _mm256_cmpeq_epi8(x, vbslash));
  return _mm256_or_si256(_mm256_or_si256(is_c0, q_or_b),
                         _mm256_cmpeq_epi8(x, v7f));
}

}  // namespace x86_avx2

// With at least 64 input bytes, every block after the first can use
// staggered in-bounds loads for its three preceding bytes. Each AVX2
// lane uses the same 16-entry table.
[[gnu::noinline]] HOSQ_TARGET_AVX2 inline auto valid_utf8_blocks_x86(
    std::string_view input) noexcept -> bool {
  constexpr auto tables = utf8_pair_tables();
  const auto high = _mm_set1_epi8(-128);
  const auto high32 = _mm256_set1_epi8(-128);
  const auto nibble32 = _mm256_set1_epi8(15);
  const auto prev_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[0].data()));
  const auto prev_lo32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[1].data()));
  const auto cur_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[2].data()));
  auto errors32 = _mm256_setzero_si256();
  const auto* begin = input.data();
  const auto* last = begin + input.size() - 32;
  const auto first = x86_avx2::load32(begin);
  const auto history = _mm256_permute2x128_si256(first, first, 0x08);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    first, _mm256_alignr_epi8(first, history, 15),
                    _mm256_alignr_epi8(first, history, 14),
                    _mm256_alignr_epi8(first, history, 13), prev_hi32, prev_lo32,
                    cur_hi32, nibble32, high32));
  for (const auto* at = begin + 32; at < last; at += 32) {
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::utf8_check_block(
                      x86_avx2::load32(at), x86_avx2::load32(at - 1),
                      x86_avx2::load32(at - 2), x86_avx2::load32(at - 3),
                      prev_hi32, prev_lo32, cur_hi32, nibble32, high32));
  }
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    x86_avx2::load32(last), x86_avx2::load32(last - 1),
                    x86_avx2::load32(last - 2), x86_avx2::load32(last - 3),
                    prev_hi32, prev_lo32, cur_hi32, nibble32, high32));
  const auto limits = _mm_setr_epi8(127, 127, 127, 127, 127, 127, 127, 127, 127,
                                    127, 127, 127, 127, 0x6f, 0x5f, 0x3f);
  const auto truncated =
      _mm_cmpgt_epi8(_mm_xor_si128(x86_avx2::load16(last + 16), high), limits);
  const auto combined =
      _mm256_or_si256(errors32, _mm256_zextsi128_si256(truncated));
  return _mm256_testz_si256(combined, combined) != 0;
}

// Single-pass AVX2 validator for valid UTF-8 with no JSON escape bytes
// (< 0x20, '"', '\\', 0x7f). Requires input.size() >= 64.
[[gnu::noinline]] HOSQ_TARGET_AVX2 inline auto valid_utf8_plain_x86(
    std::string_view input) noexcept -> bool {
  constexpr auto tables = utf8_pair_tables();
  const auto high = _mm_set1_epi8(-128);
  const auto high32 = _mm256_set1_epi8(-128);
  const auto nibble32 = _mm256_set1_epi8(15);
  const auto zero = _mm256_setzero_si256();
  const auto v20 = _mm256_set1_epi8(0x20);
  const auto v7f = _mm256_set1_epi8(0x7f);
  const auto vquote = _mm256_set1_epi8('"');
  const auto vbslash = _mm256_set1_epi8('\\');
  const auto prev_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[0].data()));
  const auto prev_lo32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[1].data()));
  const auto cur_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[2].data()));
  auto errors32 = zero;
  const auto* begin = input.data();
  const auto* last = begin + input.size() - 32;
  const auto first = x86_avx2::load32(begin);
  const auto history = _mm256_permute2x128_si256(first, first, 0x08);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    first, _mm256_alignr_epi8(first, history, 15),
                    _mm256_alignr_epi8(first, history, 14),
                    _mm256_alignr_epi8(first, history, 13), prev_hi32, prev_lo32,
                    cur_hi32, nibble32, high32));
  errors32 = _mm256_or_si256(
      errors32,
      x86_avx2::text_special_block(first, zero, v20, v7f, vquote, vbslash));
  for (const auto* at = begin + 32; at < last; at += 32) {
    const auto x = x86_avx2::load32(at);
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::utf8_check_block(
                      x, x86_avx2::load32(at - 1), x86_avx2::load32(at - 2),
                      x86_avx2::load32(at - 3), prev_hi32, prev_lo32, cur_hi32,
                      nibble32, high32));
    errors32 = _mm256_or_si256(
        errors32,
        x86_avx2::text_special_block(x, zero, v20, v7f, vquote, vbslash));
  }
  const auto tail = x86_avx2::load32(last);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    tail, x86_avx2::load32(last - 1), x86_avx2::load32(last - 2),
                    x86_avx2::load32(last - 3), prev_hi32, prev_lo32, cur_hi32,
                    nibble32, high32));
  errors32 = _mm256_or_si256(
      errors32,
      x86_avx2::text_special_block(tail, zero, v20, v7f, vquote, vbslash));
  const auto limits = _mm_setr_epi8(127, 127, 127, 127, 127, 127, 127, 127, 127,
                                    127, 127, 127, 127, 0x6f, 0x5f, 0x3f);
  const auto truncated =
      _mm_cmpgt_epi8(_mm_xor_si128(x86_avx2::load16(last + 16), high), limits);
  const auto combined =
      _mm256_or_si256(errors32, _mm256_zextsi128_si256(truncated));
  return _mm256_testz_si256(combined, combined) != 0;
}

// Single-pass AVX2 YAML UTF-8 + control-byte validator with 64-byte ASCII fast
// skip. Falls back to the scalar validator on error or short inputs.
[[gnu::noinline]] HOSQ_TARGET_AVX2 inline auto valid_yaml_utf8_x86(
    std::string_view input) noexcept -> bool {
  constexpr auto tables = utf8_pair_tables();
  const auto high = _mm_set1_epi8(-128);
  const auto high32 = _mm256_set1_epi8(-128);
  const auto nibble32 = _mm256_set1_epi8(15);
  const auto zero = _mm256_setzero_si256();
  const auto v20 = _mm256_set1_epi8(0x20);
  const auto v5e = _mm256_set1_epi8(0x5e);
  const auto v7f = _mm256_set1_epi8(0x7f);
  const auto vtab = _mm256_set1_epi8('\t');
  const auto vlf = _mm256_set1_epi8('\n');
  const auto vcr = _mm256_set1_epi8('\r');
  const auto prev_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[0].data()));
  const auto prev_lo32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[1].data()));
  const auto cur_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[2].data()));
  auto errors32 = zero;
  const auto* begin = input.data();
  const auto* last = begin + input.size() - 32;
  const auto first = x86_avx2::load32(begin);
  const auto history = _mm256_permute2x128_si256(first, first, 0x08);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    first, _mm256_alignr_epi8(first, history, 15),
                    _mm256_alignr_epi8(first, history, 14),
                    _mm256_alignr_epi8(first, history, 13), prev_hi32, prev_lo32,
                    cur_hi32, nibble32, high32));
  errors32 = _mm256_or_si256(
      errors32,
      x86_avx2::yaml_ctrl_block(first, zero, v20, v7f, vtab, vlf, vcr));
  auto prev = first;
  const auto* at = begin + 32;
  for (; at + 64 <= last; at += 64) {
    const auto a = x86_avx2::load32(at);
    const auto b = x86_avx2::load32(at + 32);
    const auto all_or = _mm256_or_si256(_mm256_or_si256(a, b), prev);
    if (_mm256_movemask_epi8(all_or) == 0) {
      const auto p0 = _mm256_subs_epu8(_mm256_sub_epi8(a, v20), v5e);
      const auto p1 = _mm256_subs_epu8(_mm256_sub_epi8(b, v20), v5e);
      const auto non_print = _mm256_or_si256(p0, p1);
      if (!_mm256_testz_si256(non_print, non_print)) {
        errors32 = _mm256_or_si256(
            errors32,
            _mm256_or_si256(
                x86_avx2::yaml_ctrl_block(a, zero, v20, v7f, vtab, vlf, vcr),
                x86_avx2::yaml_ctrl_block(b, zero, v20, v7f, vtab, vlf, vcr)));
      }
      prev = b;
      continue;
    }
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::utf8_check_block(
                      a, x86_avx2::load32(at - 1), x86_avx2::load32(at - 2),
                      x86_avx2::load32(at - 3), prev_hi32, prev_lo32, cur_hi32,
                      nibble32, high32));
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::utf8_check_block(
                      b, x86_avx2::load32(at + 31), x86_avx2::load32(at + 30),
                      x86_avx2::load32(at + 29), prev_hi32, prev_lo32, cur_hi32,
                      nibble32, high32));
    errors32 = _mm256_or_si256(
        errors32,
        _mm256_or_si256(
            x86_avx2::yaml_ctrl_block(a, zero, v20, v7f, vtab, vlf, vcr),
            x86_avx2::yaml_ctrl_block(b, zero, v20, v7f, vtab, vlf, vcr)));
    prev = b;
  }
  for (; at < last; at += 32) {
    const auto x = x86_avx2::load32(at);
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::utf8_check_block(
                      x, x86_avx2::load32(at - 1), x86_avx2::load32(at - 2),
                      x86_avx2::load32(at - 3), prev_hi32, prev_lo32, cur_hi32,
                      nibble32, high32));
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::yaml_ctrl_block(x, zero, v20, v7f, vtab, vlf, vcr));
  }
  const auto last_v = x86_avx2::load32(last);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    last_v, x86_avx2::load32(last - 1),
                    x86_avx2::load32(last - 2), x86_avx2::load32(last - 3),
                    prev_hi32, prev_lo32, cur_hi32, nibble32, high32));
  errors32 = _mm256_or_si256(
      errors32,
      x86_avx2::yaml_ctrl_block(last_v, zero, v20, v7f, vtab, vlf, vcr));
  const auto limits = _mm_setr_epi8(127, 127, 127, 127, 127, 127, 127, 127, 127,
                                    127, 127, 127, 127, 0x6f, 0x5f, 0x3f);
  const auto truncated =
      _mm_cmpgt_epi8(_mm_xor_si128(x86_avx2::load16(last + 16), high), limits);
  const auto combined =
      _mm256_or_si256(errors32, _mm256_zextsi128_si256(truncated));
  return _mm256_testz_si256(combined, combined) != 0;
}

template <bool CheckUtf8 = true>
inline auto valid_yaml_utf8_simd(std::string_view input) noexcept -> bool {
  return CheckUtf8 && input.size() >= 64 && cpu_supports_avx2() &&
         valid_yaml_utf8_x86(input);
}

// Check every byte against locally inferred UTF-8 ranges using AVX2.
// Returns the last certified character boundary so the general validator can
// resume on irregular text.
template <bool PlainText = false>
[[gnu::noinline]] HOSQ_TARGET_AVX2 inline auto copy_utf8_interval_prefix_x86(
    std::string_view in, char* out) noexcept -> std::size_t {
  const auto* s = ::hosq::detail::byte_data(in.data());
  if (in.size() < 128) return 0;
  std::uint8_t high = 0;
  for (unsigned j = 0; j < 16; ++j) high |= s[j];
  if (high < 128) return 0;
  std::size_t guess = 16;
  while (guess > 12 && (s[guess] & 0xc0) == 0x80) --guess;
  std::uint8_t changed = 0;
  for (unsigned j = 0; j < 16; ++j) changed |= s[j] ^ s[j + guess];
  if (changed & 0xc0) return 0;
  const Utf8Intervals<PlainText> desc(s);
  const auto k = desc.stride;
  if (!k) return 0;
  const auto low16 = x86_avx2::load16(desc.low.data());
  const auto span16 = x86_avx2::load16(desc.span.data());
  std::size_t i = 0;
  if (k == 16) {
    const auto low32 = _mm256_broadcastsi128_si256(low16);
    const auto span32 = _mm256_broadcastsi128_si256(span16);
    for (; in.size() - i >= 64; i += 64) {
      const auto a = x86_avx2::load32(s + i);
      const auto b = x86_avx2::load32(s + i + 32);
      const auto ea = _mm256_subs_epu8(_mm256_sub_epi8(a, low32), span32);
      const auto eb = _mm256_subs_epu8(_mm256_sub_epi8(b, low32), span32);
      const auto bad = _mm256_or_si256(ea, eb);
      if (!_mm256_testz_si256(bad, bad)) break;
      std::memcpy(out + i, &a, sizeof(a));
      std::memcpy(out + i + 32, &b, sizeof(b));
    }
    return i;
  }
  for (; in.size() - i >= k + 16; i += 2 * k) {
    const auto a = x86_avx2::load16(s + i);
    const auto b = x86_avx2::load16(s + i + k);
    const auto ea = _mm_subs_epu8(_mm_sub_epi8(a, low16), span16);
    const auto eb = _mm_subs_epu8(_mm_sub_epi8(b, low16), span16);
    const auto bad = _mm_or_si128(ea, eb);
    if (!_mm_testz_si128(bad, bad)) break;
    std::memcpy(out + i, &a, sizeof(a));
    std::memcpy(out + i + k, &b, sizeof(b));
  }
  return i;
}

inline auto valid_binary_owned_utf8(std::string_view input) -> bool;

// The caller supplies fresh storage and at least 64 bytes of input.
[[gnu::noinline]] HOSQ_TARGET_AVX2 inline auto copy_valid_long_binary_utf8_x86(
    std::string_view input, char* output) noexcept -> bool {
  std::size_t i = 0;
  for (; input.size() - i >= 64; i += 64) {
    const auto lo = x86_avx2::load32(input.data() + i);
    const auto hi = x86_avx2::load32(input.data() + i + 32);
    if (_mm256_movemask_epi8(_mm256_or_si256(lo, hi)) != 0) break;
    std::memcpy(output + i, &lo, sizeof(lo));
    std::memcpy(output + i + 32, &hi, sizeof(hi));
  }
  if (input.size() - i >= 128)
    i += copy_utf8_interval_prefix_x86<false>(
        std::string_view(input.data() + i, input.size() - i), output + i);
  const auto rest = std::string_view(input.data() + i, input.size() - i);
  if (rest.empty()) return true;
  if (rest.size() < 64) {
    if (!valid_binary_owned_utf8(rest)) return false;
    std::memcpy(output + i, rest.data(), rest.size());
    return true;
  }
  constexpr auto tables = utf8_pair_tables();
  const auto high32 = _mm256_set1_epi8(-128);
  const auto nibble32 = _mm256_set1_epi8(15);
  const auto prev_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[0].data()));
  const auto prev_lo32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[1].data()));
  const auto cur_hi32 =
      _mm256_broadcastsi128_si256(x86_avx2::load16(tables[2].data()));
  auto errors32 = _mm256_setzero_si256();
  const auto* src = rest.data();
  char* dst = output + i;
  const std::size_t n = rest.size();
  const std::size_t tail = n % 32;
  const auto first = x86_avx2::load32(src);
  std::memcpy(dst, &first, sizeof(first));
  const auto history0 = _mm256_permute2x128_si256(first, first, 0x08);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    first, _mm256_alignr_epi8(first, history0, 15),
                    _mm256_alignr_epi8(first, history0, 14),
                    _mm256_alignr_epi8(first, history0, 13), prev_hi32,
                    prev_lo32, cur_hi32, nibble32, high32));
  auto prev = first;
  for (std::size_t j = 32; j < n - tail; j += 32) {
    const auto* p = src + j;
    const auto x = x86_avx2::load32(p);
    std::memcpy(dst + j, &x, sizeof(x));
    errors32 = _mm256_or_si256(
        errors32, x86_avx2::utf8_check_block(
                      x, x86_avx2::load32(p - 1), x86_avx2::load32(p - 2),
                      x86_avx2::load32(p - 3), prev_hi32, prev_lo32, cur_hi32,
                      nibble32, high32));
    prev = x;
  }
  alignas(32) std::array<char, 32> last{};
  if (tail != 0) {
    std::memcpy(last.data(), src + (n - tail), tail);
    std::memcpy(dst + (n - tail), last.data(), tail);
  }
  const auto last_v = x86_avx2::load32(last.data());
  const auto history_last = _mm256_permute2x128_si256(prev, last_v, 0x21);
  errors32 = _mm256_or_si256(
      errors32, x86_avx2::utf8_check_block(
                    last_v, _mm256_alignr_epi8(last_v, history_last, 15),
                    _mm256_alignr_epi8(last_v, history_last, 14),
                    _mm256_alignr_epi8(last_v, history_last, 13), prev_hi32,
                    prev_lo32, cur_hi32, nibble32, high32));
  return _mm256_testz_si256(errors32, errors32) != 0;
}

inline auto copy_valid_long_binary_utf8(std::string_view input,
                                        char* output) noexcept -> bool {
  if (cpu_supports_avx2() && input.size() >= 64)
    return copy_valid_long_binary_utf8_x86(input, output);
  if (!valid_binary_owned_utf8(input)) return false;
  if (!input.empty()) std::memcpy(output, input.data(), input.size());
  return true;
}
#endif
#if defined(__aarch64__) && defined(__ARM_NEON)
inline auto invalid_utf8_multibyte(std::string_view input) -> std::size_t;
#endif
template <bool Vectorize, bool BinaryReader = false>
constexpr auto invalid_utf8_impl(std::string_view input) -> std::size_t {
  std::size_t i = 0;
  if (!std::is_constant_evaluated()) {
#if defined(__aarch64__) && defined(__ARM_NEON)
    if constexpr (Vectorize) {
      while (input.size() - i >= 64) {
        const auto* bytes = ::hosq::detail::byte_data(input.data() + i);
        unsigned char high = 0;
        for (std::size_t j = 0; j < 16; ++j) {
          const auto combined = static_cast<unsigned char>(
              bytes[j] | bytes[j + 16] | bytes[j + 32] | bytes[j + 48]);
          high = std::max(high, combined);
        }
        if (high >= 0x80) break;
        i += 64;
      }
      // Revisit only the first mixed block to preserve exact error offsets.
    }
#endif
#if HOSQ_X86_AVX2_AVAILABLE
    if constexpr (Vectorize && BinaryReader) {
      if (input.size() >= 64 && cpu_supports_avx2()) {
        __m128i first;
        std::memcpy(&first, input.data(), sizeof(first));
        if (_mm_movemask_epi8(first) != 0) {
          return valid_utf8_blocks_x86(input) ? input.size()
                                              : invalid_utf8_impl<false>(input);
        }
        i = 16;
      }
    }
#endif
    while (input.size() - i >= 16) {
      std::array<std::uint64_t, 2> words{};
      std::memcpy(words.data(), input.data() + i, 16);
      if ((words[0] | words[1]) & 0x8080808080808080ULL) break;
      i += 16;
    }
    if (input.size() - i >= 8) {
      std::uint64_t word{};
      std::memcpy(&word, input.data() + i, 8);
      if ((word & 0x8080808080808080ULL) == 0) i += 8;
    }
  }
  for (; i < input.size();) {
    const auto start = i;
    const unsigned first = static_cast<unsigned char>(input[i++]);
    if (first < 0x80) continue;
#if defined(__aarch64__) && defined(__ARM_NEON)
    if constexpr (Vectorize) {
      if (!std::is_constant_evaluated() && input.size() - start >= 16)
        return start + invalid_utf8_multibyte(std::string_view(
                           input.data() + start, input.size() - start));
    }
#endif
#if HOSQ_X86_AVX2_AVAILABLE
    if constexpr (Vectorize) {
      if (!std::is_constant_evaluated() && input.size() - start >= 64 &&
          cpu_supports_avx2()) {
        const auto rest =
            std::string_view(input.data() + start, input.size() - start);
        if (valid_utf8_blocks_x86(rest)) return input.size();
        return start + invalid_utf8_impl<false>(rest);
      }
    }
#endif
    if (first >= 0xe1 && first <= 0xef && first != 0xed &&
        input.size() - i >= 2) {
      const unsigned b1 = static_cast<unsigned char>(input[i]);
      const unsigned b2 = static_cast<unsigned char>(input[i + 1]);
      if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) == 0xa0u) [[likely]] {
        i += 2;
        continue;
      }
    } else if (first >= 0xc2 && first <= 0xdf && i < input.size()) {
      if ((static_cast<unsigned char>(input[i]) & 0xc0u) == 0x80u) [[likely]] {
        ++i;
        continue;
      }
    }
    unsigned n = 0, code = 0, minimum = 0;
    if (first >= 0xc2 && first <= 0xdf) {
      n = 1;
      code = first & 31;
      minimum = 0x80;
    } else if (first >= 0xe0 && first <= 0xef) {
      n = 2;
      code = first & 15;
      minimum = 0x800;
    } else if (first >= 0xf0 && first <= 0xf4) {
      n = 3;
      code = first & 7;
      minimum = 0x10000;
    } else
      return start;
    if (n > input.size() - i) return start;
    for (unsigned j = 0; j < n; ++j) {
      const unsigned b = static_cast<unsigned char>(input[i++]);
      if ((b & 0xc0) != 0x80) return i - 1;
      code = (code << 6) | (b & 63);
    }
    if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
      return start;
  }
  return input.size();
}

// Called only after the ASCII prefix scan encountered a non-ASCII byte.
#if defined(__aarch64__) && defined(__ARM_NEON)
[[gnu::noinline]] inline auto invalid_utf8_multibyte(std::string_view input)
    -> std::size_t {
  const auto prefix = regular_utf8_prefix<false>(input);
  input.remove_prefix(prefix);
  if (input.size() >= 16 && valid_utf8_blocks(input))
    return prefix + input.size();
  return prefix + invalid_utf8_impl<false>(input);
}
#endif
constexpr auto invalid_utf8_offset(std::string_view input) -> std::size_t {
  return invalid_utf8_impl<true>(input);
}
#if HOSQ_X86_AVX2_AVAILABLE
[[gnu::noinline]] inline auto binary_ascii_prefix(std::string_view input)
    -> std::size_t {
  std::size_t i = 0;
  for (; input.size() - i >= 64; i += 64) {
    std::array<std::uint64_t, 8> words{};
    std::memcpy(words.data(), input.data() + i, 64);
    std::uint64_t bits = 0;
    for (auto word : words) bits |= word;
    if (bits & 0x8080808080808080ULL) break;
  }
  return i;
}

[[gnu::noinline]] inline auto invalid_long_binary_utf8_offset(
    std::string_view input) -> std::size_t {
  const auto i = binary_ascii_prefix(input);
  return i + invalid_utf8_impl<true, true>(
                 std::string_view(input.data() + i, input.size() - i));
}
#endif

// Keep short strings on the same validator. Only the binary owned-string
// reader speculates on long ASCII; the generic parse still owns diagnostics.
constexpr auto invalid_binary_utf8_offset(std::string_view input)
    -> std::size_t {
  return invalid_utf8_impl<true, true>(input);
}

// The two bounded loads cover every byte, including unaligned strings.
// Non-ASCII input always goes through the complete UTF-8 validator.
inline auto short_ascii(std::string_view input) noexcept -> bool {
  const auto n = input.size();
  if (n >= 4 && n <= 8) {
    std::uint32_t first{}, last{};
    std::memcpy(&first, input.data(), sizeof(first));
    std::memcpy(&last, input.data() + n - sizeof(last), sizeof(last));
    return ((first | last) & 0x80808080u) == 0;
  }
  if (n > 8 && n <= 16) {
    std::uint64_t first{}, last{};
    std::memcpy(&first, input.data(), sizeof(first));
    std::memcpy(&last, input.data() + n - sizeof(last), sizeof(last));
    return ((first | last) & 0x8080808080808080ULL) == 0;
  }
  return false;
}

inline auto valid_binary_owned_utf8(std::string_view input) -> bool {
  if (short_ascii(input)) return true;
#if HOSQ_X86_AVX2_AVAILABLE
  if (input.size() >= 1024) [[unlikely]]
    return invalid_long_binary_utf8_offset(input) == input.size();
#endif
  return invalid_binary_utf8_offset(input) == input.size();
}

#if (HOSQ_X86_AVX2_AVAILABLE ||                        \
     (defined(__aarch64__) && defined(__ARM_NEON))) && \
    defined(__cpp_lib_string_resize_and_overwrite)
#if defined(__aarch64__) && defined(__ARM_NEON)
// Expose the freshly constructed string to libc++ so it can omit the
// reallocation and old-buffer copy from resize_and_overwrite.
[[gnu::flatten]]
#endif
[[gnu::noinline]] inline auto copy_new_binary_owned_string(
    std::string& slot, std::string_view input) -> bool {
  std::string decoded;
  bool valid = false;
#if defined(__cpp_exceptions)
  try {
#endif
    decoded.resize_and_overwrite(
        input.size(), [&](char* out, std::size_t n) -> auto {
          valid = copy_valid_long_binary_utf8(input, out);
          return n;
        });
#if defined(__cpp_exceptions)
  } catch (...) {
    // Preserve validation-before-allocation behavior if allocation fails.
    if (!valid_binary_owned_utf8(input)) return false;
    throw;
  }
#endif
  if (valid) slot = std::move(decoded);
  return valid;
}
#endif

template <bool CheckUtf8 = true>
inline auto read_new_binary_owned_string(std::string& slot,
                                         std::string_view input) -> bool {
  if constexpr (!CheckUtf8) {
    slot.assign(input);
    return true;
  }
#if (HOSQ_X86_AVX2_AVAILABLE ||                        \
     (defined(__aarch64__) && defined(__ARM_NEON))) && \
    defined(__cpp_lib_string_resize_and_overwrite)
  // Bound the speculative allocation; other sizes validate before copying.
  if (input.size() >= 1024 && input.size() <= 8192)
    return copy_new_binary_owned_string(slot, input);
#endif
  if (!valid_binary_owned_utf8(input)) return false;
  slot.assign(input.data(), input.size());
  return true;
}
#if !(defined(__aarch64__) && defined(__ARM_NEON)) && !HOSQ_X86_AVX2_AVAILABLE
template <bool CheckUtf8 = true>
inline auto valid_yaml_utf8_simd(std::string_view) noexcept -> bool {
  return false;
}
#endif

}  // namespace hosq::detail
