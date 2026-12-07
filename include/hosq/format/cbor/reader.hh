#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <utility>

#include "hosq/context.hh"
#include "hosq/detail/byte_data.hh"
#include "hosq/detail/native_reader.hh"
#include "hosq/entry.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/typed_decode.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::cbor {

// RFC 8949 CBOR reader supporting definite and indefinite arrays/maps,
// float16/32/64, negative integers, binary payloads, and semantic tag unwrap.
template <std::size_t MaxDepth = 64,
          FrameStorage Storage = FrameStorage::dynamic>
class Reader : public ReaderBase<Reader<MaxDepth, Storage>>,
               public ::hosq::detail::NativeFrameReaderAccess<
                   ::hosq::detail::PackedCountedFrame, MaxDepth, Storage> {
  static constexpr std::uint64_t indefinite_remaining =
      std::numeric_limits<std::uint64_t>::max();

  using Access =
      ::hosq::detail::NativeFrameReaderAccess<::hosq::detail::PackedCountedFrame,
                                              MaxDepth, Storage>;
  using Access::fail;
  using Access::need;
  using Access::report_error_info;
  using Access::scalar_token;
  using Access::signed_bits;
  using Access::uint_bytes;

 public:
  static constexpr bool zero_allocation_reader = Storage == FrameStorage::fixed;

  using Access::read_semantic;
  using typename Access::state_type;

  // A definite sequence of records supplies the common map header directly.
  // All tags, other element types, and exceptional boundaries use
  // next_token_impl.
  template <Expect E>
    requires(E == Expect::next_element_or_end)
  HOSQ_ALWAYS_INLINE auto next_token_impl(state_type& s) const -> bool;

  auto next_token_impl(state_type& s) const -> bool;
};

template <std::size_t MaxDepth>
using ZeroAllocReader = Reader<MaxDepth, FrameStorage::fixed>;

}  // namespace hosq::cbor

namespace hosq {

template <std::size_t N, FrameStorage StorageMode>
struct ReaderTraits<cbor::Reader<N, StorageMode>> {
  using direct_collect_reader = cbor::Reader<N, StorageMode>;
  static constexpr Format format = Format::cbor;
  static constexpr bool is_binary_format = true;
};

namespace ext {

template <std::size_t N, FrameStorage StorageMode>
struct DecodeNumber<cbor::Reader<N, StorageMode>> : detail::NativeDecodeNumber {
};

template <std::size_t N, FrameStorage StorageMode>
struct DecodeNumberInto<cbor::Reader<N, StorageMode>>
    : detail::NativeDecodeNumberInto {};

template <std::size_t N, FrameStorage StorageMode, class Element>
struct DecodeArraySizeHint<cbor::Reader<N, StorageMode>, Element> {
  [[nodiscard]] auto operator()(
      const typename cbor::Reader<N, StorageMode>::state_type& s) const
      -> std::size_t;
};

template <std::size_t N, FrameStorage StorageMode>
struct DecodeBoolean<cbor::Reader<N, StorageMode>>
    : detail::NativeDecodeBoolean {};

template <std::size_t N, FrameStorage StorageMode>
struct DecodeStringView<cbor::Reader<N, StorageMode>>
    : detail::NativeDecodeStringView {};

template <std::size_t N, FrameStorage StorageMode>
struct DecodeSkipValue<cbor::Reader<N, StorageMode>> {
  using Reader = cbor::Reader<N, StorageMode>;

  template <class T, TryPhase Phase>
  auto operator()(DecodeContext<T, Reader, Phase>& ctx) const -> void;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, DecodeContext<T, Reader, Phase>&) const
      -> void;

  template <class T, TryPhase Phase>
  auto operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx) const
      -> void;

  template <class T, TryPhase Phase>
  auto operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx) const
      -> void;
};

template <std::size_t N, FrameStorage StorageMode>
struct EntryInput<cbor::Reader<N, StorageMode>> {
  using Reader = cbor::Reader<N, StorageMode>;
  using State = typename Reader::state_type;

  template <bool DecodeShortArraysOnStack = false, class Value>
  static HOSQ_ALWAYS_INLINE auto try_decode_local(Value& value,
                                                  const unsigned char*& p,
                                                  const unsigned char* end,
                                                  std::size_t depth) -> bool;

  template <bool SkipUnknown = true, class... Entries>
  auto decode_projection_members(
      std::tuple<Entries&...>& entries, Reader& reader, State& s,
      ::hosq::detail::MemberBits<sizeof...(Entries)>& seen) const -> bool;

  template <class... Entries, class Fallback>
  auto decode_ordered_entries(std::tuple<Entries&...>& entries, Reader&,
                              State& s, Fallback& fallback,
                              std::size_t* prefix = nullptr) const -> bool;
};

}  // namespace ext

static_assert(ReaderConcept<cbor::Reader<>>);

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::cbor::detail {

using ::hosq::detail::wire_integer::load_be;

// RFC 8949 Appendix D half-precision IEEE-754 float16 decode.
[[gnu::noinline]] inline auto decode_half(std::uint16_t half) noexcept
    -> double {
  const unsigned exponent = (half >> 10) & 31;
  const unsigned fraction = half & 1023;
  const auto sign = static_cast<std::uint64_t>(half >> 15) << 63;
  if (exponent == 0) {
    // The smallest binary16 subnormal is exactly 2^-24.
    const double value = static_cast<double>(fraction) * 0x1p-24;
    return sign ? -value : value;
  }
  // Widen a normal by rebiasing its exponent (1023 - 15). Preserve the
  // existing canonical quiet NaN and its sign, rather than its payload.
  const auto magnitude =
      exponent == 31
          ? std::bit_cast<std::uint64_t>(
                fraction == 0 ? std::numeric_limits<double>::infinity()
                              : std::numeric_limits<double>::quiet_NaN())
          : (static_cast<std::uint64_t>(exponent + 1008) << 52) |
                (static_cast<std::uint64_t>(fraction) << 42);
  return std::bit_cast<double>(sign | magnitude);
}

HOSQ_ALWAYS_INLINE auto read_arg(const unsigned char*& p,
                                 const unsigned char* end, unsigned ai,
                                 std::uint64_t& arg) noexcept -> bool {
  if (ai < 24) {
    arg = ai;
    return true;
  }
  const auto available = end - p;
  switch (ai) {
    case 24:
      if (available < 1) return false;
      arg = *p++;
      return true;
    case 25:
      if (available < 2) return false;
      arg = load_be(p, 2);
      p += 2;
      return true;
    case 26:
      if (available < 4) return false;
      arg = load_be(p, 4);
      p += 4;
      return true;
    case 27:
      if (available < 8) return false;
      arg = load_be(p, 8);
      p += 8;
      return true;
    default:
      return false;
  }
}

inline auto read_string_span(const unsigned char*& p, const unsigned char* end,
                             std::string_view& out) noexcept -> bool {
  if (p >= end) return false;
  const unsigned ib = *p;
  if ((ib >> 5) != 3) return false;
  const unsigned ai = ib & 31;
  if (ai == 31) return false;
  const unsigned char* q = p + 1;
  std::uint64_t n = 0;
  if (!read_arg(q, end, ai, n)) return false;
  if (std::cmp_greater(n, end - q)) return false;
  out = {::hosq::detail::char_data(q), static_cast<std::size_t>(n)};
  p = q + static_cast<std::size_t>(n);
  return true;
}

template <std::integral T>
HOSQ_ALWAYS_INLINE auto read_int_local(const unsigned char*& p,
                                       const unsigned char* end, T& out) noexcept
    -> bool {
  if (p >= end) return false;
  const unsigned ib = *p;
  // Negative integer encodings cannot fit an unsigned destination.
  constexpr unsigned major_limit = std::signed_integral<T> ? 2u : 1u;
  if (ib >= (major_limit << 5)) return false;
  const unsigned major = ib >> 5;
  const unsigned ai = ib & 31;
  if constexpr (std::signed_integral<T> &&
                std::numeric_limits<T>::digits >= 16) {
    // Wider signed destinations can consume a 16-bit CBOR argument directly:
    // both arg and -1 - arg are representable for any 16-bit argument.
    if (ai == 25) {
      if (end - p < 3) return false;
      const auto arg = static_cast<T>(load_be(p + 1, 2));
      out = static_cast<T>(major == 0 ? arg : -1 - arg);
      p += 3;
      return true;
    }
  }
  const unsigned char* q = p + 1;
  std::uint64_t arg = 0;
  if (!read_arg(q, end, ai, arg)) return false;
  // Major type 1 encodes -1 - arg, so signed positive and negative
  // destinations share the same maximum representable argument.
  if (!std::in_range<T>(arg)) return false;
  const auto magnitude = static_cast<T>(arg);
  if constexpr (std::signed_integral<T>)
    out = static_cast<T>(major == 0 ? magnitude : -1 - magnitude);
  else
    out = magnitude;
  p = q;
  return true;
}

HOSQ_ALWAYS_INLINE auto read_double_local(const unsigned char*& p,
                                          const unsigned char* end,
                                          double& out) noexcept -> bool {
  if (p >= end) return false;
  const unsigned ib = *p;
  if (ib == 0xfb) {
    if (end - p < 9) return false;
    out = std::bit_cast<double>(load_be(p + 1, 8));
    p += 9;
    return true;
  }
  if (ib == 0xfa) {
    if (end - p < 5) return false;
    out = static_cast<double>(
        std::bit_cast<float>(static_cast<std::uint32_t>(load_be(p + 1, 4))));
    p += 5;
    return true;
  }
  if (ib == 0xf9) {
    if (end - p < 3) return false;
    out = decode_half(static_cast<std::uint16_t>(load_be(p + 1, 2)));
    p += 3;
    return true;
  }
  return false;
}

template <std::size_t MaxDepth>
inline auto skip_items(const unsigned char*& p, const unsigned char* end,
                       std::uint64_t count, bool indefinite_root,
                       std::size_t base_depth, ErrorCode& err) noexcept -> bool {
  struct Frame {
    std::uint64_t remaining;
    bool indefinite;
    bool map_indef;
  };

  std::array<Frame, MaxDepth + 2> stack{};
  std::size_t sp = 0;
  stack[0] = {count, indefinite_root, false};
  while (true) {
    auto& top = stack[sp];
    if (!top.indefinite && top.remaining == 0) {
      if (sp == 0) return true;
      --sp;
      continue;
    }
    if (p >= end) {
      err = ErrorCode::unexpected_eof;
      return false;
    }
    if (top.indefinite && *p == 0xff) {
      ++p;
      if (sp == 0) return true;
      --sp;
      continue;
    }
    if (!top.indefinite) --top.remaining;

    const unsigned ib = *p++;
    const unsigned major = ib >> 5;
    const unsigned ai = ib & 31;
    if (major == 0 || major == 1) {
      std::uint64_t arg = 0;
      if (!read_arg(p, end, ai, arg)) {
        err =
            ai > 27 ? ErrorCode::invalid_type_marker : ErrorCode::unexpected_eof;
        return false;
      }
      continue;
    }
    if (major == 2 || major == 3) {
      if (ai == 31) {
        while (true) {
          if (p >= end) {
            err = ErrorCode::unexpected_eof;
            return false;
          }
          if (*p == 0xff) {
            ++p;
            break;
          }
          const unsigned cb = *p++;
          if ((cb >> 5) != major || (cb & 31) == 31) {
            err = ErrorCode::invalid_token;
            return false;
          }
          std::uint64_t len = 0;
          if (!read_arg(p, end, cb & 31, len) ||
              std::cmp_greater(len, end - p)) {
            err = ErrorCode::unexpected_eof;
            return false;
          }
          p += static_cast<std::size_t>(len);
        }
        continue;
      }
      std::uint64_t len = 0;
      if (!read_arg(p, end, ai, len) || std::cmp_greater(len, end - p)) {
        err =
            ai > 27 ? ErrorCode::invalid_type_marker : ErrorCode::unexpected_eof;
        return false;
      }
      p += static_cast<std::size_t>(len);
      continue;
    }
    if (major == 4 || major == 5) {
      if (base_depth + sp >= MaxDepth) {
        err = ErrorCode::depth_limit_exceeded;
        return false;
      }
      if (ai == 31) {
        stack[++sp] = {0, true, major == 5};
        continue;
      }
      std::uint64_t n = 0;
      if (!read_arg(p, end, ai, n)) {
        err =
            ai > 27 ? ErrorCode::invalid_type_marker : ErrorCode::unexpected_eof;
        return false;
      }
      const std::uint64_t items = major == 5 ? n * 2ULL : n;
      if (items > 0) stack[++sp] = {items, false, false};
      continue;
    }
    if (major == 6) {
      std::uint64_t tag = 0;
      if (!read_arg(p, end, ai, tag)) {
        err = ErrorCode::invalid_token;
        return false;
      }
      // Tagged item still consumes the same slot; restore count.
      if (!top.indefinite) ++top.remaining;
      continue;
    }
    // Major type 7: simple values and floats.
    if (ai <= 23) continue;
    if (ai == 24) {
      if (p >= end) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      ++p;
      continue;
    }
    if (ai >= 25 && ai <= 27) {
      const unsigned w = 1u << (ai - 24);
      if (std::cmp_less(end - p, w)) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      p += w;
      continue;
    }
    err = ErrorCode::invalid_type_marker;
    return false;
  }
}

}  // namespace hosq::cbor::detail

namespace hosq::cbor {

template <std::size_t MaxDepth, FrameStorage Storage>
template <Expect E>
  requires(E == Expect::next_element_or_end)
HOSQ_ALWAYS_INLINE auto Reader<MaxDepth, Storage>::next_token_impl(
    state_type& s) const -> bool {
  if (!s.failure && !s.frames.empty() && s.frames.size() < MaxDepth &&
      s.pos < s.input.size()) {
    const auto ib = static_cast<unsigned char>(s.input[s.pos]);
    auto& frame = s.frames.back();
    if (ib >= 0xa0 && ib <= 0xb7 && frame.end() == TokenType::ArrayEnd &&
        frame.remaining() && frame.remaining() != indefinite_remaining) {
      frame.consume();
      s.scalar = {};
      s.started = true;
      s.token = {s.pos++, 1, TokenType::ObjectBegin, 0};
      s.frames.emplace_back(::hosq::detail::PackedCountedFrame::counted(
          TokenType::ObjectEnd, std::size_t{2} * (ib - 0xa0u)));
      return true;
    }
  }
  return next_token_impl(s);
}

template <std::size_t MaxDepth, FrameStorage Storage>
inline auto Reader<MaxDepth, Storage>::next_token_impl(state_type& s) const
    -> bool {
  using C = ::hosq::detail::NativeContext;
  if (s.failure) return false;
  if (!s.frames.empty()) {
    const auto& top = s.frames.back();
    if (top.remaining() == 0) {
      const auto end = top.end();
      s.frames.pop_back();
      s.token = {s.pos, 0, end, 0};
      return true;
    }
    if (top.remaining() == indefinite_remaining) {
      if (!need(s, 1, s.input.size())) return false;
      if (static_cast<unsigned char>(s.input[s.pos]) == 0xff) {
        if (top.end() == TokenType::ObjectEnd && !top.key())
          return fail(s, ErrorCode::invalid_token,
                      "odd number of items in indefinite CBOR map");
        ++s.pos;
        const auto end = top.end();
        s.frames.pop_back();
        s.token = {s.pos - 1, 1, end, 0};
        return true;
      }
    }
  }
  if (s.started && s.frames.empty()) {
    if (s.pos != s.input.size())
      return fail(s, ErrorCode::trailing_data, "data after CBOR root");
    s.token = {s.pos, 0, TokenType::End, 0};
    return true;
  }

  // Consume any leading CBOR semantic tags (major type 6).
  while (true) {
    if (!need(s, 1, s.input.size())) return false;
    const unsigned ib = static_cast<unsigned char>(s.input[s.pos]);
    if ((ib >> 5) != 6) break;
    ++s.pos;
    const unsigned ai = ib & 31;
    if (ai >= 24 && ai <= 27) {
      const unsigned w = 1u << (ai - 24);
      if (!need(s, w, s.input.size())) return false;
      s.pos += w;
    } else if (ai > 27) {
      return fail(s, ErrorCode::invalid_type_marker, "invalid CBOR tag");
    }
  }

  if (!need(s, 1, s.input.size())) return false;
  const auto start = s.pos;
  const unsigned ib = static_cast<unsigned char>(s.input[s.pos++]);
  const unsigned major = ib >> 5;
  const unsigned ai = ib & 31;
  if (!s.frames.empty()) {
    auto& top = s.frames.back();
    if (top.remaining() != indefinite_remaining)
      top.consume();
    else if (top.end() == TokenType::ObjectEnd)
      top.toggle_key();
  }
  s.started = true;
  s.scalar = {};

  auto read_uint = [&](std::uint64_t& out) -> bool {
    if (ai < 24) {
      out = ai;
      return true;
    }
    if (ai > 27)
      return fail(s, ErrorCode::invalid_type_marker,
                  "reserved CBOR additional info");
    const unsigned w = 1u << (ai - 24);
    if (!need(s, w, s.input.size())) return false;
    out = uint_bytes(s, w);
    return true;
  };

  if (major == 0) {
    std::uint64_t v = 0;
    if (!read_uint(v)) return false;
    s.scalar = v;
    scalar_token(s, start, C::number);
    return true;
  }
  if (major == 1) {
    std::uint64_t mag = 0;
    if (!read_uint(mag)) return false;
    if (mag >
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
      return fail(s, ErrorCode::out_of_range,
                  "CBOR negative integer below int64 min");
    s.scalar = static_cast<std::int64_t>(-1 - static_cast<std::int64_t>(mag));
    scalar_token(s, start, C::number);
    return true;
  }
  if (major == 2 || major == 3) {
    if (ai == 31)
      return fail(s, ErrorCode::unsupported_type,
                  "indefinite-length CBOR strings are unsupported");
    std::uint64_t n = 0;
    if (!read_uint(n)) return false;
    if (n > std::numeric_limits<std::size_t>::max())
      return fail(s, ErrorCode::invalid_length,
                  "CBOR payload exceeds address space");
    if (!need(s, static_cast<std::size_t>(n), s.input.size())) return false;
    const auto offset = s.pos;
    s.pos += static_cast<std::size_t>(n);
    scalar_token(s, offset, major == 3 ? C::string : C::binary);
    return true;
  }
  if (major == 4 || major == 5) {
    if (s.frames.size() >= MaxDepth)
      return fail(s, ErrorCode::depth_limit_exceeded, "CBOR container depth");
    const bool map = major == 5;
    std::uint64_t rem = indefinite_remaining;
    if (ai != 31) {
      std::uint64_t n = 0;
      if (!read_uint(n)) return false;
      if (map && n > std::numeric_limits<std::uint64_t>::max() / 2)
        return fail(s, ErrorCode::invalid_length, "CBOR map count overflow");
      rem = map ? n * 2ULL : n;
      if (rem >= ::hosq::detail::PackedCountedFrame::count_mask)
        return fail(s, ErrorCode::invalid_length, "CBOR container count");
    }
    s.frames.push_back(::hosq::detail::PackedCountedFrame::counted(
        map ? TokenType::ObjectEnd : TokenType::ArrayEnd, rem));
    s.token = {start, s.pos - start,
               map ? TokenType::ObjectBegin : TokenType::ArrayBegin, 0};
    return true;
  }
  if (major == 7) {
    if (ai == 20 || ai == 21) {
      s.scalar = (ai == 21);
      scalar_token(s, start, C::boolean);
      return true;
    }
    if (ai == 22 || ai == 23) {
      scalar_token(s, start, C::null);
      return true;
    }
    if (ai == 25) {
      if (!need(s, 2, s.input.size())) return false;
      s.scalar =
          detail::decode_half(static_cast<std::uint16_t>(uint_bytes(s, 2)));
      scalar_token(s, start, C::number);
      return true;
    }
    if (ai == 26) {
      if (!need(s, 4, s.input.size())) return false;
      s.scalar = static_cast<double>(
          std::bit_cast<float>(static_cast<std::uint32_t>(uint_bytes(s, 4))));
      scalar_token(s, start, C::number);
      return true;
    }
    if (ai == 27) {
      if (!need(s, 8, s.input.size())) return false;
      s.scalar = std::bit_cast<double>(uint_bytes(s, 8));
      scalar_token(s, start, C::number);
      return true;
    }
  }
  return fail(s, ErrorCode::invalid_type_marker,
              "unsupported CBOR simple value or marker");
}

}  // namespace hosq::cbor

namespace hosq::ext {

template <std::size_t N, FrameStorage StorageMode, class Element>
inline auto
DecodeArraySizeHint<cbor::Reader<N, StorageMode>, Element>::operator()(
    const typename cbor::Reader<N, StorageMode>::state_type& s) const
    -> std::size_t {
  if (s.failure || s.frames.empty() || s.token.type != TokenType::ArrayBegin)
    return 0;
  const auto& f = s.frames.back();
  if (f.end() != TokenType::ArrayEnd || f.remaining() > s.input.size() - s.pos)
    return 0;
  // Never speculatively allocate an arbitrary amount on an unverified count.
  constexpr auto byte_limit = std::size_t{1024} * 1024;
  constexpr std::size_t count_limit = byte_limit / sizeof(Element);
  return f.remaining() <= count_limit ? static_cast<std::size_t>(f.remaining())
                                      : count_limit;
}

template <std::size_t N, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeSkipValue<cbor::Reader<N, StorageMode>>::operator()(
    DecodeContext<T, Reader, Phase>& ctx) const -> void {
  auto& reader = ctx.reader();
  auto& s = ctx.reader_state();
  if constexpr (Phase == TryPhase::normal) {
    if (!reader.next_token(s)) [[unlikely]]
      return;
  }
  if (s.token.type == TokenType::Scalar) return;
  if (s.token.type == TokenType::ObjectBegin ||
      s.token.type == TokenType::ArrayBegin) {
    if (s.frames.empty()) return;
    const auto frame = s.frames.back();
    s.frames.pop_back();
    const auto* base = ::hosq::detail::byte_data(s.input.data());
    const auto* p = base + s.pos;
    const auto* end = base + s.input.size();
    const bool indef =
        frame.remaining() == std::numeric_limits<std::uint64_t>::max();
    ErrorCode err = ErrorCode::ok;
    if (!cbor::detail::skip_items<N>(p, end, indef ? 0 : frame.remaining(),
                                     indef, s.frames.size() + 1, err)) {
      s.pos = static_cast<std::size_t>(p - base);
      ::hosq::detail::report_reader_error(reader, s,
                                          {err, s.pos, "CBOR skip failed"});
      s.token = {s.pos, 0, TokenType::Error, 0};
      return;
    }
    s.pos = static_cast<std::size_t>(p - base);
    s.token = {s.pos, 0, frame.end(), 0};
    return;
  }
  ::hosq::detail::report_reader_error(
      reader, s,
      {ErrorCode::type_mismatch, s.token.offset,
       "CBOR decode::skip expected scalar, array, or object"});
}

template <std::size_t N, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeSkipValue<cbor::Reader<N, StorageMode>>::operator()(
    const ScalarView&, DecodeContext<T, Reader, Phase>&) const -> void {}

template <std::size_t N, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeSkipValue<cbor::Reader<N, StorageMode>>::operator()(
    const ObjectView&, DecodeContext<T, Reader, Phase>& ctx) const -> void {
  (*this)(ctx);
}

template <std::size_t N, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeSkipValue<cbor::Reader<N, StorageMode>>::operator()(
    const ArrayView&, DecodeContext<T, Reader, Phase>& ctx) const -> void {
  (*this)(ctx);
}

template <std::size_t N, FrameStorage StorageMode>
template <bool DecodeShortArraysOnStack, class Value>
HOSQ_ALWAYS_INLINE auto
EntryInput<cbor::Reader<N, StorageMode>>::try_decode_local(
    Value& value, const unsigned char*& p, const unsigned char* end,
    std::size_t depth) -> bool {
  using Dec = typename Value::decoder_type;
  using Storage = typename Value::storage_type;
  if constexpr (::hosq::detail::BinaryOwnedStringPipeline<Dec>::value) {
    std::string_view sv;
    if (!cbor::detail::read_string_span(p, end, sv)) return false;
    if constexpr (::hosq::detail::BinaryOwnedStringPipeline<Dec>::is_once) {
      return ::hosq::detail::read_new_binary_owned_string(value.value(), sv);
    } else {
      if (!::hosq::detail::valid_binary_owned_utf8(sv)) return false;
      value.value().assign(sv.data(), sv.size());
      return true;
    }
  } else if constexpr (::hosq::detail::TypedNumArrayPipelineInfo<Dec>::value) {
    using ArrayInfo = ::hosq::detail::TypedNumArrayPipelineInfo<Dec>;
    using ElemT = typename ArrayInfo::elem_type;
    constexpr bool is_float = ArrayInfo::floating;
    if (depth >= N || p >= end) return false;
    const unsigned ib = *p;
    if ((ib >> 5) != 4u) return false;
    if (ib == 0x80) {
      value.value() = std::vector<ElemT>{};
      ++p;
      return true;
    }
    const unsigned ai = ib & 31u;
    if (ai == 31u) return false;
    const unsigned char* cur = p + 1;
    std::uint64_t len = 0;
    if (!cbor::detail::read_arg(cur, end, ai, len)) return false;
    if (std::cmp_greater(len, end - cur)) return false;
    // Inline-length arrays fit in bounded stack storage. Validate before
    // constructing the vector so no element is initialized and overwritten.
    // The declaration-order prefix keeps the sized-vector path below.
    if constexpr (DecodeShortArraysOnStack &&
                  ((is_float && std::same_as<ElemT, double>) ||
                   (!is_float && std::integral<ElemT>))) {
      if (ai < 24u) {
        std::array<ElemT, 23> decoded{};
        auto* const stop = decoded.data() + static_cast<std::size_t>(len);
        for (auto* out = decoded.data(); out != stop; ++out) {
          if constexpr (is_float) {
            if (!cbor::detail::read_double_local(cur, end, *out)) return false;
          } else {
            if (!cbor::detail::read_int_local(cur, end, *out)) return false;
          }
        }
        value.value() = std::vector<ElemT>(decoded.data(), stop);
        p = cur;
        return true;
      }
    }
    // A definite array has proven capacity: decode into the sized scratch
    // vector without a push_back capacity branch for every scalar.
    std::vector<ElemT> vec(static_cast<std::size_t>(len));
    for (auto& element : vec) {
      if constexpr (is_float) {
        if constexpr (std::same_as<ElemT, double>) {
          if (!cbor::detail::read_double_local(cur, end, element)) return false;
        } else {
          return false;
        }
      } else {
        if (!cbor::detail::read_int_local(cur, end, element)) return false;
      }
    }
    value.value() = std::move(vec);
    p = cur;
    return true;
  }
  if constexpr (decode::detail::Number<Storage>) {
    if constexpr (std::same_as<Dec,
                               Pipeline<scan::detail::ScanScalar{},
                                        decode::detail::NumberImpl<Storage>{},
                                        store::detail::AssignImpl{}>>) {
      if constexpr (std::integral<Storage> && !std::same_as<Storage, bool>) {
        Storage v{};
        if (!cbor::detail::read_int_local(p, end, v)) return false;
        value.value() = v;
        return true;
      } else if constexpr (std::same_as<Storage, double>) {
        double v{};
        if (!cbor::detail::read_double_local(p, end, v)) return false;
        value.value() = v;
        return true;
      }
    }
  }
  if constexpr (std::same_as<Dec, Pipeline<scan::detail::ScanScalar{},
                                           decode::detail::StringViewImpl{},
                                           store::detail::AssignImpl{}>>) {
    std::string_view sv;
    if (!cbor::detail::read_string_span(p, end, sv)) return false;
    value.value() = sv;
    return true;
  } else if constexpr (std::same_as<Dec,
                                    Pipeline<scan::detail::ScanScalar{},
                                             decode::detail::BooleanImpl{},
                                             store::detail::AssignImpl{}>>) {
    if (p >= end || (*p != 0xf4 && *p != 0xf5)) return false;
    value.value() = (*p++ == 0xf5);
    return true;
  } else {
    using Inner = Storage;
    if constexpr (std::integral<Inner> && !std::same_as<Inner, bool>) {
      if constexpr (std::same_as<
                        Dec,
                        Pipeline<scan::detail::ScanScalar{},
                                 decode::detail::TypedNumberImpl<Inner, false>{},
                                 store::detail::OnceImpl{}>>) {
        Inner v{};
        if (!cbor::detail::read_int_local(p, end, v)) return false;

        value.value() = v;
        return true;
      }
    }
    if constexpr (std::same_as<
                      Dec,
                      Pipeline<scan::detail::ScanScalar{},
                               decode::detail::TypedNumberImpl<double, true>{},
                               store::detail::OnceImpl{}>>) {
      double v{};
      if (!cbor::detail::read_double_local(p, end, v)) return false;

      value.value() = v;
      return true;
    } else if constexpr (std::same_as<
                             Dec, Pipeline<scan::detail::ScanScalar{},
                                           decode::detail::TypedBooleanImpl{},
                                           store::detail::OnceImpl{}>>) {
      if (p >= end || (*p != 0xf4 && *p != 0xf5)) return false;

      value.value() = *p++ == 0xf5;
      return true;
    } else if constexpr (std::same_as<Dec,
                                      Pipeline<scan::detail::ScanScalar{},
                                               decode::detail::ScalarCodecImpl<
                                                   std::nullptr_t>{},
                                               store::detail::OnceImpl{}>>) {
      if (p >= end || (*p != 0xf6 && *p != 0xf7)) return false;
      ++p;

      value.value() = nullptr;
      return true;
    }
  }
  return false;
}

template <std::size_t N, FrameStorage StorageMode>
template <bool SkipUnknown, class... Entries>
auto EntryInput<cbor::Reader<N, StorageMode>>::decode_projection_members(
    std::tuple<Entries&...>& entries, Reader& reader, State& s,
    ::hosq::detail::MemberBits<sizeof...(Entries)>& seen) const -> bool {
  if (s.failure || s.frames.empty() ||
      s.frames.back().end() != TokenType::ObjectEnd ||
      s.frames.back().remaining() == std::numeric_limits<std::uint64_t>::max())
    return false;
  const auto* base = ::hosq::detail::byte_data(s.input.data());
  const auto* p = base + s.pos;
  const auto* end = base + s.input.size();
  std::uint64_t rem = s.frames.back().remaining();
  bool ok = true;

  auto handlers = [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
    return std::tuple{meta::make_handler<
        std::remove_cvref_t<Entries>::key_literal>([&]() HOSQ_ALWAYS_INLINE_ATTR
                                                   -> void {
      if (seen[I]) {
        ok = false;
        return;
      }
      auto& item = std::get<I>(entries);
      auto& val = ::hosq::detail::EntryAccess::value_elem(item);
      using Value = std::remove_cvref_t<decltype(val)>;
      using Ctx =
          DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
      if constexpr (std::is_void_v<decltype(val.decode(std::declval<Ctx&>()))>) {
        const auto* saved = p;
        if (try_decode_local<true>(val, p, end, s.frames.size())) {
          seen.set(I);
          return;
        }
        p = saved;
        s.pos = static_cast<std::size_t>(p - base);
        s.frames.back().set_remaining(rem + 1);
        if (!::hosq::detail::decode_binary_member_with_token_reader<Ctx>(
                val, reader, s)) {
          ok = false;
          return;
        }
        p = base + s.pos;
        rem = s.frames.back().remaining();
        seen.set(I);
        return;
      }
      ok = false;
    })...};
  }(std::index_sequence_for<Entries...>{});

  while (rem >= 2) {
    const auto* key_start = p;
    std::string_view key;
    if (!cbor::detail::read_string_span(p, end, key)) {
      if constexpr (SkipUnknown) {
        p = key_start;
        ErrorCode err = ErrorCode::ok;
        if (!cbor::detail::skip_items<N>(p, end, 2, false, s.frames.size(),
                                         err)) {
          s.pos = static_cast<std::size_t>(key_start - base);
          s.frames.back().set_remaining(rem);
          return false;
        }
        rem -= 2;
        continue;
      } else {
        s.pos = static_cast<std::size_t>(key_start - base);
        s.frames.back().set_remaining(rem);
        return false;
      }
    }
    rem -= 2;
    if (meta::match(key, handlers)) {
      if (!ok) {
        if (!s.failure) {
          s.pos = static_cast<std::size_t>(key_start - base);
          s.frames.back().set_remaining(rem + 2);
        }
        return false;
      }
    } else if constexpr (SkipUnknown) {
      ErrorCode err = ErrorCode::ok;
      if (!cbor::detail::skip_items<N>(p, end, 1, false, s.frames.size(), err)) {
        s.pos = static_cast<std::size_t>(key_start - base);
        s.frames.back().set_remaining(rem + 2);
        return false;
      }
    } else {
      s.pos = static_cast<std::size_t>(key_start - base);
      s.frames.back().set_remaining(rem + 2);
      return false;
    }
  }
  if (rem == 0) {
    s.pos = static_cast<std::size_t>(p - base);
    s.frames.pop_back();
    s.token = {s.pos, 0, TokenType::ObjectEnd, 0};
    return true;
  }
  s.pos = static_cast<std::size_t>(p - base);
  s.frames.back().set_remaining(rem);
  return false;
}

template <std::size_t N, FrameStorage StorageMode>
template <class... Entries, class Fallback>
auto EntryInput<cbor::Reader<N, StorageMode>>::decode_ordered_entries(
    std::tuple<Entries&...>& entries, Reader&, State& s, Fallback& fallback,
    std::size_t* prefix) const -> bool {
  if (s.failure || s.frames.empty() ||
      s.frames.back().end() != TokenType::ObjectEnd)
    return false;
  if (s.frames.back().remaining() == std::numeric_limits<std::uint64_t>::max()) {
    (void)std::apply(
        [&](auto&... entry) -> bool { return (fallback(entry) && ...); },
        entries);
    return false;
  }
  const auto* base = ::hosq::detail::byte_data(s.input.data());
  const auto* p = base + s.pos;
  const auto* end = base + s.input.size();
  std::uint64_t rem = s.frames.back().remaining();
  const std::size_t depth = s.frames.size();
  std::size_t consumed = 0;
  auto read_next_declared_member = [&]<class Entry>(Entry& entry)
                                       HOSQ_ALWAYS_INLINE_ATTR -> bool {
    using RawEntry = std::remove_cvref_t<Entry>;
    if constexpr (::hosq::detail::ConstKeyEntryT<RawEntry>) {
      constexpr auto key = RawEntry::key_literal.view();
      const auto* key_start = p;
      bool key_matched = false;
      if constexpr (key.size() <= 23) {
        // Compare the canonical short-string header and contents together.
        static constexpr auto wire_key = []() -> auto {
          constexpr auto name = RawEntry::key_literal.view();
          std::array<unsigned char, name.size() + 1> bytes{};
          bytes[0] = static_cast<unsigned char>(0x60 + name.size());
          std::copy(name.begin(), name.end(), bytes.begin() + 1);
          return bytes;
        }();
        if (static_cast<std::size_t>(end - p) >= wire_key.size() &&
            std::memcmp(p, wire_key.data(), wire_key.size()) == 0) {
          p += 1 + key.size();
          key_matched = true;
        }
      } else {
        std::string_view ksv;
        if (cbor::detail::read_string_span(p, end, ksv) && ksv == key) {
          key_matched = true;
        }
      }
      if (key_matched) {
        auto& val = ::hosq::detail::EntryAccess::value_elem(entry);
        if (try_decode_local(val, p, end, depth)) {
          ++consumed;
          return true;
        }
      }
      p = key_start;
    }
    return false;
  };
  // Only the verified prefix is committed. After a mismatch the original
  // decoder resumes at the first unread key, never repeating field effects.
  bool complete = false;
  if (rem >= 2 * sizeof...(Entries)) {
    complete = std::apply(
        [&](auto&... entry) -> auto {
          return (read_next_declared_member(entry) && ...);
        },
        entries);
    rem -= 2 * consumed;
  }
  if (prefix) *prefix = consumed;
  if (!complete) {
    s.pos = static_cast<std::size_t>(p - base);
    s.frames.back().set_remaining(rem);
    if (prefix) return false;
    const auto resume = [&](auto& entry) -> auto {
      if (consumed) {
        --consumed;
        return true;
      }
      return fallback(entry) && !s.failure;
    };
    if (!std::apply(
            [&](auto&... entry) -> auto { return (resume(entry) && ...); },
            entries))
      return false;
    rem = s.frames.back().remaining();
    p = base + s.pos;
  }
  if (rem == 0) {
    s.pos = static_cast<std::size_t>(p - base);
    s.frames.pop_back();
    s.token = {s.pos, 0, TokenType::ObjectEnd, 0};
    return true;
  }
  s.pos = static_cast<std::size_t>(p - base);
  s.frames.back().set_remaining(rem);
  return false;
}

}  // namespace hosq::ext
