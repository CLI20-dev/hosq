#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__x86_64__) && defined(__AVX2__)
#include <immintrin.h>
#endif

namespace hosq::detail {
// Three nibble-indexed masks for invalid adjacent byte combinations.
constexpr auto utf8_pair_tables() noexcept {
  enum : std::uint8_t {
    missing = 1,
    unexpected = 2,
    e0_low = 4,
    surrogate = 8,
    f4_high = 16,
    c0_c1 = 32,
    f0_low = 64,
    both = 128,
  };
  return [] {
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
#if defined(__aarch64__) && defined(__ARM_NEON)
// For each adjacent pair (p,x), intersect masks indexed by p's high and
// low nibbles and x's high nibble. Each bit describes a disallowed pair,
// except `both`, which must match the need for a 3rd or 4th continuation.
template <bool Copy = false>
inline auto valid_utf8_blocks(std::string_view input,
                              char* output = nullptr) noexcept -> bool {
  constexpr auto tables = utf8_pair_tables();
  const auto prev_hi = vld1q_u8(tables[0].data());
  const auto prev_lo = vld1q_u8(tables[1].data());
  const auto cur_hi = vld1q_u8(tables[2].data());
  auto prev = vdupq_n_u8(0), errors = prev;
  const auto check = [&](uint8x16_t x, uint8x16_t p1, uint8x16_t p2,
                         uint8x16_t p3) {
    const auto pair =
        vandq_u8(vqtbl1q_u8(prev_hi, vshrq_n_u8(p1, 4)),
                 vandq_u8(vqtbl1q_u8(prev_lo, vandq_u8(p1, vdupq_n_u8(15))),
                          vqtbl1q_u8(cur_hi, vshrq_n_u8(x, 4))));
    const auto more =
        vorrq_u8(vcgeq_u8(p2, vdupq_n_u8(0xe0)), vcgeq_u8(p3, vdupq_n_u8(0xf0)));
    errors = vorrq_u8(errors, veorq_u8(pair, vandq_u8(more, vdupq_n_u8(0x80))));
  };
  // The first block and the zero-padded tail use register history.
  const auto adjacent = [&](uint8x16_t x) {
    check(x, vextq_u8(prev, x, 15), vextq_u8(prev, x, 14),
          vextq_u8(prev, x, 13));
  };
  // Both source and destination spans cover input.size() bytes (at least 16).
  const auto* begin = reinterpret_cast<const std::uint8_t*>(input.data());
  const auto first = vld1q_u8(begin);
  if constexpr (Copy) vst1q_u8(reinterpret_cast<std::uint8_t*>(output), first);
  adjacent(first);
  prev = first;
  // Each interior window, including its three preceding bytes, lies within
  // the original span. Staggered loads remove a loop-carried shift chain.
  for (std::size_t i = 16; i < input.size() - input.size() % 16; i += 16) {
    const auto block = vld1q_u8(begin + i);
    if constexpr (Copy) {
      vst1q_u8(reinterpret_cast<std::uint8_t*>(output + i), block);
      // A copy can overlap earlier bytes; retain the original register history.
      adjacent(block);
    } else {
      check(block, vld1q_u8(begin + i - 1), vld1q_u8(begin + i - 2),
            vld1q_u8(begin + i - 3));
    }
    prev = block;
  }
  const auto tail = input.size() % 16;
  // An overlapping load, shifted with a byte lookup, avoids staging the
  // final partial block and appends an ASCII sentinel for truncated sequences.
  const uint8x16_t lanes = {0, 1, 2,  3,  4,  5,  6,  7,
                            8, 9, 10, 11, 12, 13, 14, 15};
  const auto last = vld1q_u8(begin + input.size() - 16);
  if constexpr (Copy)
    vst1q_u8(reinterpret_cast<uint8_t*>(output + input.size() - 16), last);
  adjacent(vqtbl1q_u8(
      last, vaddq_u8(lanes, vdupq_n_u8(static_cast<std::uint8_t>(16 - tail)))));
  return vmaxvq_u8(errors) == 0;
}
#endif
#if defined(__x86_64__) && defined(__AVX2__)
// Each window has a 16-byte table and up to three bytes of register history.
[[gnu::noinline]] inline auto valid_utf8_blocks_x86(
    std::string_view input) noexcept -> bool {
  constexpr auto tables = utf8_pair_tables();
  const auto load = [](const void* ptr) {
    return _mm_loadu_si128(static_cast<const __m128i_u*>(ptr));
  };
  const auto high = _mm_set1_epi8(-128);
  const auto nibble = _mm_set1_epi8(15);
  const auto hi = [&](auto x) { return _mm_and_si128(_mm_srli_epi16(x, 4), nibble); };
  const auto prev_hi = load(tables[0].data());
  const auto prev_lo = load(tables[1].data());
  const auto cur_hi = load(tables[2].data());
  auto prev = _mm_setzero_si128();
  auto errors = prev;
  const auto check = [&](__m128i x) {
    const auto p1 = _mm_alignr_epi8(x, prev, 15);
    const auto p2 = _mm_alignr_epi8(x, prev, 14);
    const auto p3 = _mm_alignr_epi8(x, prev, 13);
    const auto pair = _mm_and_si128(
        _mm_shuffle_epi8(prev_hi, hi(p1)),
        _mm_and_si128(_mm_shuffle_epi8(prev_lo, _mm_and_si128(p1, nibble)),
                      _mm_shuffle_epi8(cur_hi, hi(x))));
    const auto more = _mm_or_si128(
        _mm_cmpgt_epi8(_mm_xor_si128(p2, high), _mm_set1_epi8(0x5f)),
        _mm_cmpgt_epi8(_mm_xor_si128(p3, high), _mm_set1_epi8(0x6f)));
    errors = _mm_or_si128(
        errors, _mm_xor_si128(pair, _mm_and_si128(more, high)));
    prev = x;
  };
  const auto* begin = input.data();
  const auto tail = input.size() % 16;
  for (std::size_t i = 0; i < input.size() - tail; i += 16)
    check(load(begin + i));
  // Read the final 16 bytes in bounds, slide the tail to the front and
  // zero-pad the remainder, including an ASCII sentinel for truncation.
  const auto lanes = _mm_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7,
                                  8, 9, 10, 11, 12, 13, 14, 15);
  const auto shifted = _mm_add_epi8(lanes, _mm_set1_epi8(
      static_cast<char>(16 - tail)));
  const auto mask = _mm_or_si128(shifted, _mm_cmpgt_epi8(shifted, nibble));
  check(_mm_shuffle_epi8(load(begin + input.size() - 16), mask));
  return _mm_testz_si128(errors, errors) != 0;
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
        const auto* bytes =
            reinterpret_cast<const unsigned char*>(input.data() + i);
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
    while (input.size() - i >= 16) {
      std::array<std::uint64_t, 2> words;
      std::memcpy(words.data(), input.data() + i, 16);
      if ((words[0] | words[1]) & 0x8080808080808080ULL) break;
      i += 16;
    }
    if (input.size() - i >= 8) {
      std::uint64_t word;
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
      if (!std::is_constant_evaluated() && input.size() - start >= 64)
        return start + invalid_utf8_multibyte(input.substr(start));
    }
#endif
#if defined(__x86_64__) && defined(__AVX2__)
    if constexpr (Vectorize && BinaryReader) {
      if (!std::is_constant_evaluated() && input.size() - start >= 64) {
        const auto rest = input.substr(start);
        if (valid_utf8_blocks_x86(rest)) return input.size();
        return start + invalid_utf8_impl<false>(rest);
      }
    }
#endif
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
  return valid_utf8_blocks(input) ? input.size()
                                  : invalid_utf8_impl<false>(input);
}
#endif
constexpr auto invalid_utf8_offset(std::string_view input) -> std::size_t {
  return invalid_utf8_impl<true>(input);
}
#if defined(__x86_64__) && defined(__AVX2__)
[[gnu::noinline]] inline auto binary_ascii_prefix(std::string_view input)
    -> std::size_t {
  std::size_t i = 0;
  for (; input.size() - i >= 64; i += 64) {
    std::array<std::uint64_t, 8> words;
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
  return i + invalid_utf8_impl<true, true>(input.substr(i));
}
#endif

// Keep short strings on the same validator. Only the binary owned-string
// reader speculates on long ASCII; the generic parse still owns diagnostics.
constexpr auto invalid_binary_utf8_offset(std::string_view input) -> std::size_t {
  return invalid_utf8_impl<true, true>(input);
}

inline auto valid_binary_owned_utf8(std::string_view input) -> bool {
#if defined(__x86_64__) && defined(__AVX2__)
  if (input.size() >= 1024) [[unlikely]]
    return invalid_long_binary_utf8_offset(input) == input.size();
#endif
  return invalid_binary_utf8_offset(input) == input.size();
}
}  // namespace hosq::detail
