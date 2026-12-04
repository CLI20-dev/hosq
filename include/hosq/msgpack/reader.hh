#pragma once

#include <array>
#include <cstring>
#include <vector>

#include "hosq/context.hh"
#include "hosq/detail/native_reader.hh"
#include "hosq/entry.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/typed_decode.hh"

namespace hosq::msgpack {
// All map key types remain traversable for decode::skip. Constant object
// schemas require string keys. Binary and extension values are opaque scalars.
template <std::size_t MaxDepth = 64>
class Reader : public ReaderBase<Reader<MaxDepth>>,
               public detail::NativeReaderAccess {
 public:
  using detail::NativeReaderAccess::read_semantic;
  auto read_semantic(const state_type& s, InstantValue& output) const -> bool {
    output = {};
    if (!extension_token(s)) return false;
    const auto raw = s.input.substr(s.token.offset, s.token.length);
    if (static_cast<unsigned char>(raw.front()) != 0xff) {
      detail::report_reader_error(*this, s,
                                  {ErrorCode::type_mismatch, s.token.offset,
                                   "expected MessagePack timestamp extension"});
      return false;
    }
    const auto payload = raw.substr(1);
    auto uint_at = [&](std::size_t offset, unsigned count) {
      std::uint64_t result = 0;
      for (unsigned i = 0; i < count; ++i)
        result = (result << 8) | static_cast<unsigned char>(payload[offset + i]);
      return result;
    };
    InstantValue result;
    switch (payload.size()) {
      case 4:
        result.seconds = static_cast<std::int64_t>(uint_at(0, 4));
        break;
      case 8: {
        const auto packed = uint_at(0, 8);
        result.nanoseconds = static_cast<std::uint32_t>(packed >> 34);
        result.seconds = static_cast<std::int64_t>(packed & 0x3ffffffffULL);
        break;
      }
      case 12:
        result.nanoseconds = static_cast<std::uint32_t>(uint_at(0, 4));
        result.seconds = std::bit_cast<std::int64_t>(uint_at(4, 8));
        break;
      default:
        detail::report_reader_error(
            *this, s,
            {ErrorCode::invalid_length, s.token.offset,
             "MessagePack timestamp requires 4, 8, or 12 bytes"});
        return false;
    }
    if (result.nanoseconds >= 1000000000) {
      detail::report_reader_error(
          *this, s,
          {ErrorCode::out_of_range, s.token.offset,
           "MessagePack timestamp nanoseconds exceed 999999999"});
      return false;
    }
    output = result;
    return true;
  }
  auto read_semantic(const state_type& s, ExtensionValue& output) const -> bool {
    output = {};
    if (!extension_token(s)) return false;
    const auto raw = s.input.substr(s.token.offset, s.token.length);
    if (static_cast<unsigned char>(raw.front()) == 0xff) {
      InstantValue timestamp;
      if (!read_semantic(s, timestamp)) return false;
    }
    output.type =
        std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(raw.front()));
    output.payload.reserve(raw.size() - 1);
    for (unsigned char byte : raw.substr(1))
      output.payload.push_back(static_cast<std::byte>(byte));
    return true;
  }
  // A definite sequence of records supplies the common map header directly.
  // All other element types and exceptional boundaries use
  // next_token_impl.
  template <Expect E>
    requires(E == Expect::next_element_or_end)
  HOSQ_ALWAYS_INLINE auto next_token_impl(state_type& s) const -> bool {
    if (!s.failure && !s.frames.empty() && s.frames.size() < MaxDepth &&
        s.pos < s.input.size()) {
      const auto ib = static_cast<unsigned char>(s.input[s.pos]);
      auto& frame = s.frames.back();
      if (ib >= 0x80 && ib <= 0x8f && frame.end == TokenType::ArrayEnd &&
          frame.remaining) {
        --frame.remaining;
        s.scalar = {};
        s.started = true;
        s.token = {s.pos++, 1, TokenType::ObjectBegin, 0};
        s.frames.emplace_back(::hosq::detail::NativeFrame::counted(
            TokenType::ObjectEnd, 2u * (ib - 0x80u)));
        return true;
      }
    }
    return next_token_impl(s);
  }
  auto next_token_impl(state_type& s) const -> bool {
    using C = detail::NativeContext;
    if (s.failure) return false;
    if (!s.frames.empty() && s.frames.back().remaining == 0) {
      const auto end = s.frames.back().end;
      s.frames.pop_back();
      s.token = {s.pos, 0, end, 0};
      return true;
    }
    if (s.started && s.frames.empty()) {
      if (s.pos != s.input.size())
        return fail(s, ErrorCode::trailing_data, "data after MessagePack root");
      s.token = {s.pos, 0, TokenType::End, 0};
      return true;
    }
    if (!need(s, 1, s.input.size())) return false;
    const auto start = s.pos;
    const unsigned m = static_cast<unsigned char>(s.input[s.pos++]);
    if (!s.frames.empty()) --s.frames.back().remaining;
    s.started = true;
    s.scalar = {};
    auto count = [&](unsigned n, std::uint64_t& result) {
      if (!need(s, n, s.input.size())) return false;
      result = uint_bytes(s, n);
      return true;
    };
    auto payload = [&](std::uint64_t n, C context) {
      if (n > std::numeric_limits<std::size_t>::max())
        return fail(s, ErrorCode::invalid_length,
                    "MessagePack payload exceeds address space");
      if (!need(s, static_cast<std::size_t>(n), s.input.size())) return false;
      const auto offset = s.pos;
      s.pos += static_cast<std::size_t>(n);
      scalar_token(s, offset, context);
      return true;
    };
    auto container = [&](std::uint64_t n, bool map) {
      if (s.frames.size() >= MaxDepth)
        return fail(s, ErrorCode::depth_limit_exceeded,
                    "MessagePack container depth");
      s.frames.push_back(::hosq::detail::NativeFrame::counted(
          map ? TokenType::ObjectEnd : TokenType::ArrayEnd, map ? n * 2 : n));
      s.token = {start, s.pos - start,
                 map ? TokenType::ObjectBegin : TokenType::ArrayBegin, 0};
      return true;
    };
    if (m <= 0x7f) {
      s.scalar = std::uint64_t{m};
      scalar_token(s, start, C::number);
      return true;
    }
    if (m >= 0xe0) {
      s.scalar = signed_bits(m, 1);
      scalar_token(s, start, C::number);
      return true;
    }
    if (m >= 0xa0 && m <= 0xbf) return payload(m & 31, C::string);
    if (m >= 0x90 && m <= 0x9f) return container(m & 15, false);
    if (m >= 0x80 && m <= 0x8f) return container(m & 15, true);
    std::uint64_t n = 0;
    if (m == 0xc0) {
      scalar_token(s, start, C::null);
      return true;
    }
    if (m == 0xc2 || m == 0xc3) {
      s.scalar = m == 0xc3;
      scalar_token(s, start, C::boolean);
      return true;
    }
    if (m >= 0xcc && m <= 0xd3) {
      const bool sign = m >= 0xd0;
      const unsigned width = 1u << (m - (sign ? 0xd0 : 0xcc));
      if (!count(width, n)) return false;
      if (sign)
        s.scalar = signed_bits(n, width);
      else
        s.scalar = n;
      scalar_token(s, start, C::number);
      return true;
    }
    if (m == 0xca || m == 0xcb) {
      if (!count(m == 0xca ? 4 : 8, n)) return false;
      s.scalar = m == 0xca ? static_cast<double>(std::bit_cast<float>(
                                 static_cast<std::uint32_t>(n)))
                           : std::bit_cast<double>(n);
      scalar_token(s, start, C::number);
      return true;
    }
    if (m >= 0xd9 && m <= 0xdb) {
      if (!count(1u << (m - 0xd9), n)) return false;
      return payload(n, C::string);
    }
    if (m >= 0xc4 && m <= 0xc6) {
      if (!count(1u << (m - 0xc4), n)) return false;
      return payload(n, C::binary);
    }
    if (m >= 0xdc && m <= 0xdf) {
      if (!count((m & 1) ? 4 : 2, n)) return false;
      return container(n, m >= 0xde);
    }
    if ((m >= 0xc7 && m <= 0xc9) || (m >= 0xd4 && m <= 0xd8)) {
      if (m <= 0xc9) {
        if (!count(1u << (m - 0xc7), n)) return false;
      } else
        n = std::uint64_t{1} << (m - 0xd4);
      // Include the signed extension type byte in the opaque token.
      return payload(n + 1, C::extension);
    }
    return fail(s, ErrorCode::invalid_type_marker,
                "reserved MessagePack marker");
  }

 private:
  auto extension_token(const state_type& s) const -> bool {
    if (s.failure) return false;
    if (s.token.type != TokenType::Scalar ||
        s.token.context !=
            static_cast<std::uint8_t>(detail::NativeContext::extension)) {
      detail::report_reader_error(*this, s,
                                  {ErrorCode::type_mismatch, s.token.offset,
                                   "expected MessagePack extension"});
      return false;
    }
    if (s.token.length == 0 || s.token.offset > s.input.size() ||
        s.token.length > s.input.size() - s.token.offset) {
      detail::report_reader_error(
          *this, s,
          {ErrorCode::invalid_length, s.token.offset,
           "MessagePack extension token requires an in-bounds type byte"});
      return false;
    }
    return true;
  }
};
}  // namespace hosq::msgpack

namespace hosq::msgpack::detail {
HOSQ_ALWAYS_INLINE auto load_be(const unsigned char* p, unsigned n) noexcept
    -> std::uint64_t {
  if constexpr (std::endian::native == std::endian::little) {
    if (n == 1) return *p;
    if (n == 2) {
      std::uint16_t v;
      std::memcpy(&v, p, 2);
      return static_cast<std::uint16_t>((v >> 8) | (v << 8));
    }
    if (n == 4) {
      std::uint32_t v;
      std::memcpy(&v, p, 4);
      return ((v & 0x000000ffU) << 24) | ((v & 0x0000ff00U) << 8) |
             ((v & 0x00ff0000U) >> 8) | ((v & 0xff000000U) >> 24);
    }
    if (n == 8) {
      std::uint64_t v;
      std::memcpy(&v, p, 8);
      return ((v & 0x00000000000000ffULL) << 56) |
             ((v & 0x000000000000ff00ULL) << 40) |
             ((v & 0x0000000000ff0000ULL) << 24) |
             ((v & 0x00000000ff000000ULL) << 8) |
             ((v & 0x000000ff00000000ULL) >> 8) |
             ((v & 0x0000ff0000000000ULL) >> 24) |
             ((v & 0x00ff000000000000ULL) >> 40) |
             ((v & 0xff00000000000000ULL) >> 56);
    }
  }
  std::uint64_t v = 0;
  for (unsigned i = 0; i < n; ++i) v = (v << 8) | p[i];
  return v;
}

template <std::size_t MaxDepth>
inline auto skip_items(const unsigned char*& p, const unsigned char* end,
                       std::uint64_t count, std::size_t base_depth,
                       ErrorCode& err) noexcept -> bool {
  if (count == 0) return true;
  std::array<std::uint64_t, MaxDepth + 2> stack{};
  std::size_t sp = 0;
  stack[0] = count;
  while (true) {
    while (stack[sp] == 0) {
      if (sp == 0) return true;
      --sp;
    }
    --stack[sp];
    if (p >= end) {
      err = ErrorCode::unexpected_eof;
      return false;
    }
    const unsigned m = *p++;
    if (m <= 0x7f || m >= 0xe0 || m == 0xc0 || m == 0xc2 || m == 0xc3) {
      continue;
    }
    if (m >= 0xa0 && m <= 0xbf) {
      const std::size_t n = m & 31;
      if (static_cast<std::size_t>(end - p) < n) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      p += n;
      continue;
    }
    if (m >= 0x90 && m <= 0x9f) {
      const std::uint64_t n = m & 15;
      if (base_depth + sp >= MaxDepth) {
        err = ErrorCode::depth_limit_exceeded;
        return false;
      }
      if (n > 0) stack[++sp] = n;
      continue;
    }
    if (m >= 0x80 && m <= 0x8f) {
      const std::uint64_t n = (m & 15) * 2ULL;
      if (base_depth + sp >= MaxDepth) {
        err = ErrorCode::depth_limit_exceeded;
        return false;
      }
      if (n > 0) stack[++sp] = n;
      continue;
    }
    if (m >= 0xcc && m <= 0xd3) {
      const std::size_t w = std::size_t{1} << (m - (m >= 0xd0 ? 0xd0 : 0xcc));
      if (static_cast<std::size_t>(end - p) < w) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      p += w;
      continue;
    }
    if (m == 0xca || m == 0xcb) {
      const std::size_t w = m == 0xca ? 4 : 8;
      if (static_cast<std::size_t>(end - p) < w) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      p += w;
      continue;
    }
    if ((m >= 0xd9 && m <= 0xdb) || (m >= 0xc4 && m <= 0xc6)) {
      const unsigned w = 1u << (m >= 0xd9 ? (m - 0xd9) : (m - 0xc4));
      if (static_cast<std::size_t>(end - p) < w) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      const std::uint64_t n = load_be(p, w);
      p += w;
      if (n > static_cast<std::uint64_t>(end - p)) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      p += static_cast<std::size_t>(n);
      continue;
    }
    if (m >= 0xdc && m <= 0xdf) {
      const unsigned w = (m & 1) ? 4 : 2;
      if (static_cast<std::size_t>(end - p) < w) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      const std::uint64_t n = load_be(p, w);
      p += w;
      if (base_depth + sp >= MaxDepth) {
        err = ErrorCode::depth_limit_exceeded;
        return false;
      }
      const std::uint64_t items = m >= 0xde ? n * 2ULL : n;
      if (items > 0) stack[++sp] = items;
      continue;
    }
    if ((m >= 0xc7 && m <= 0xc9) || (m >= 0xd4 && m <= 0xd8)) {
      std::uint64_t n = 0;
      if (m <= 0xc9) {
        const unsigned w = 1u << (m - 0xc7);
        if (static_cast<std::size_t>(end - p) < w) {
          err = ErrorCode::unexpected_eof;
          return false;
        }
        n = load_be(p, w);
        p += w;
      } else {
        n = std::uint64_t{1} << (m - 0xd4);
      }
      if (n + 1 > static_cast<std::uint64_t>(end - p)) {
        err = ErrorCode::unexpected_eof;
        return false;
      }
      p += static_cast<std::size_t>(n + 1);
      continue;
    }
    err = ErrorCode::invalid_type_marker;
    return false;
  }
}

HOSQ_ALWAYS_INLINE auto read_string_span(const unsigned char*& p,
                                         const unsigned char* end,
                                         std::string_view& out) noexcept
    -> bool {
  if (p >= end) return false;
  const unsigned m = *p;
  if (m >= 0xa0 && m <= 0xbf) {
    const std::size_t n = m & 31;
    if (static_cast<std::size_t>(end - p) < 1 + n) return false;
    out = {reinterpret_cast<const char*>(p + 1), n};
    p += 1 + n;
    return true;
  }
  if (m >= 0xd9 && m <= 0xdb) {
    const unsigned w = 1u << (m - 0xd9);
    if (static_cast<std::size_t>(end - p) < 1 + w) return false;
    const std::uint64_t n = load_be(p + 1, w);
    if (n > static_cast<std::uint64_t>(end - (p + 1 + w))) return false;
    out = {reinterpret_cast<const char*>(p + 1 + w),
           static_cast<std::size_t>(n)};
    p += 1 + w + static_cast<std::size_t>(n);
    return true;
  }
  return false;
}

// When CheckBounds is false the caller must guarantee room for the full
// nine-byte integer form. Tag and target range validation still apply.
inline constexpr std::size_t kMaxIntegerWireSize = 1 + sizeof(std::uint64_t);
template <class T, bool CheckBounds = true>
HOSQ_ALWAYS_INLINE auto read_int_local(const unsigned char*& p,
                                       const unsigned char* end, T& out) noexcept
    -> bool {
  if constexpr (CheckBounds) {
    if (p >= end) return false;
  }
  const unsigned m = *p;
  if (m <= 0x7f) {
    if (!std::in_range<T>(static_cast<std::uint64_t>(m))) return false;
    out = static_cast<T>(m);
    ++p;
    return true;
  }
  if (m >= 0xe0) {
    const auto v = static_cast<std::int64_t>(static_cast<std::int8_t>(m));
    if (!std::in_range<T>(v)) return false;
    out = static_cast<T>(v);
    ++p;
    return true;
  }
  // Select the wire type before loading to make each width a compile-time
  // constant and let the cast do the sign extension.
  auto read_fixed = [&]<class Wire>() {
    if constexpr (CheckBounds) {
      if (end - p < 1 + static_cast<std::ptrdiff_t>(sizeof(Wire))) return false;
    }
    const auto bits =
        static_cast<std::make_unsigned_t<Wire>>(load_be(p + 1, sizeof(Wire)));
    const auto v = std::bit_cast<Wire>(bits);
    if (!std::in_range<T>(v)) return false;
    out = static_cast<T>(v);
    p += 1 + sizeof(Wire);
    return true;
  };
  switch (m) {
    case 0xcc:
      return read_fixed.template operator()<std::uint8_t>();
    case 0xcd:
      return read_fixed.template operator()<std::uint16_t>();
    case 0xce:
      return read_fixed.template operator()<std::uint32_t>();
    case 0xcf:
      return read_fixed.template operator()<std::uint64_t>();
    case 0xd0:
      return read_fixed.template operator()<std::int8_t>();
    case 0xd1:
      return read_fixed.template operator()<std::int16_t>();
    case 0xd2:
      return read_fixed.template operator()<std::int32_t>();
    case 0xd3:
      return read_fixed.template operator()<std::int64_t>();
  }
  return false;
}

// Prove the byte bound once before unchecked loads. Tag and range checks
// still apply, and the caller commits the cursor only after all values pass.
inline auto read_int32_vector(const unsigned char* p, const unsigned char* end,
                              std::vector<std::int32_t>& dst) noexcept -> const
    unsigned char* {
  if (dst.size() <= static_cast<std::size_t>(end - p) / kMaxIntegerWireSize) {
    for (auto& v : dst)
      if (!read_int_local<std::int32_t, false>(p, end, v)) return nullptr;
  } else {
    for (auto& v : dst)
      if (!read_int_local(p, end, v)) return nullptr;
  }
  return p;
}

template <bool Checked = true>
HOSQ_ALWAYS_INLINE auto read_double_local(const unsigned char*& p,
                                          const unsigned char* end,
                                          double& out) noexcept -> bool {
  if (Checked && p >= end) return false;
  const unsigned m = *p;
  if (m == 0xcb) {
    if (Checked && end - p < 9) return false;
    out = std::bit_cast<double>(load_be(p + 1, 8));
    p += 9;
    return true;
  }
  if (m == 0xca) {
    if (Checked && end - p < 5) return false;
    out = static_cast<double>(
        std::bit_cast<float>(static_cast<std::uint32_t>(load_be(p + 1, 4))));
    p += 5;
    return true;
  }
  return false;
}

inline auto read_double_vector(const unsigned char*& p, const unsigned char* end,
                               std::vector<double>& out) noexcept -> bool {
  // Binary64 is the longest accepted representation (one marker + 8 bytes).
  // Only omit repeated bounds checks after proving the bound for every item.
  if (out.size() <= static_cast<std::size_t>(end - p) / 9) {
    for (auto& v : out)
      if (!read_double_local<false>(p, end, v)) return false;
  } else {
    for (auto& v : out)
      if (!read_double_local(p, end, v)) return false;
  }
  return true;
}

template <bool Floating, bool Checked = true, class T>
HOSQ_ALWAYS_INLINE auto read_typed_array_element(const unsigned char*& p,
                                                 const unsigned char* end,
                                                 T& value) noexcept -> bool {
  if constexpr (!Floating) {
    return read_int_local<T, Checked>(p, end, value);
  } else if constexpr (std::same_as<T, double>) {
    return read_double_local<Checked>(p, end, value);
  } else {
    return false;
  }
}

// Return the first unconsumed byte, or nullptr without publishing a partial
// cursor. The caller owns the destination and the single bounds proof.
template <bool Floating, bool Checked, class T>
inline auto read_fixed_array_items(const unsigned char* p,
                                   const unsigned char* end, T* dest,
                                   T* last) noexcept -> const unsigned char* {
  for (; dest != last; ++dest) {
    if (!read_typed_array_element<Floating, Checked>(p, end, *dest))
      return nullptr;
  }
  return p;
}

}  // namespace hosq::msgpack::detail

namespace hosq {
template <std::size_t N>
struct ReaderTraits<msgpack::Reader<N>> {
  static constexpr Format format = Format::msgpack;
  static constexpr bool is_binary_format = true;
};
namespace ext {
template <std::size_t N>
struct DecodeNumber<msgpack::Reader<N>> : detail::NativeDecodeNumber {};
template <std::size_t N>
struct DecodeNumberInto<msgpack::Reader<N>> : detail::NativeDecodeNumberInto {};
template <std::size_t N, class Element>
struct DecodeArraySizeHint<msgpack::Reader<N>, Element> {
  auto operator()(const typename msgpack::Reader<N>::state_type& s) const
      -> std::size_t {
    if (s.failure || s.frames.empty() || s.token.type != TokenType::ArrayBegin ||
        s.pos > s.input.size())
      return 0;
    const auto& frame = s.frames.back();
    // Each element requires at least a marker byte. Keep eager reservation
    // bounded even if a hostile header advertises a plausible count.
    if (frame.end != TokenType::ArrayEnd ||
        frame.remaining > s.input.size() - s.pos)
      return 0;
    constexpr std::size_t byte_limit = 1024 * 1024;
    constexpr auto max_count = byte_limit / sizeof(Element);
    return frame.remaining <= max_count
               ? static_cast<std::size_t>(frame.remaining)
               : max_count;
  }
};

template <std::size_t N>
struct DecodeBoolean<msgpack::Reader<N>> : detail::NativeDecodeBoolean {};
template <std::size_t N>
struct DecodeStringView<msgpack::Reader<N>> : detail::NativeDecodeStringView {};

template <std::size_t N>
struct DecodeSkipValue<msgpack::Reader<N>> {
  using Reader = msgpack::Reader<N>;
  template <class T, TryPhase Phase>
  auto operator()(DecodeContext<T, Reader, Phase>& ctx) const -> void {
    auto& reader = ctx.reader();
    auto& s = ctx.reader_state();
    if constexpr (Phase == TryPhase::normal) {
      if (!reader.next_token(s)) [[unlikely]]
        return;
    }
    const auto type = s.token.type;
    if (type == TokenType::Scalar) return;
    if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
      if (s.frames.empty()) return;
      const auto frame = s.frames.back();
      s.frames.pop_back();
      const auto* base = reinterpret_cast<const unsigned char*>(s.input.data());
      const auto* p = base + s.pos;
      const auto* end = base + s.input.size();
      ErrorCode err = ErrorCode::ok;
      if (!msgpack::detail::skip_items<N>(p, end, frame.remaining,
                                          s.frames.size() + 1, err)) {
        s.pos = static_cast<std::size_t>(p - base);
        ::hosq::detail::report_reader_error(
            reader, s, {err, s.pos, "MessagePack skip failed"});
        s.token = {s.pos, 0, TokenType::Error, 0};
        return;
      }
      s.pos = static_cast<std::size_t>(p - base);
      s.token = {s.pos, 0, frame.end, 0};
      return;
    }
    ::hosq::detail::report_reader_error(
        reader, s,
        {ErrorCode::type_mismatch, s.token.offset,
         "MessagePack decode::skip expected scalar, array, or object"});
  }
  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, DecodeContext<T, Reader, Phase>&) const
      -> void {}
  template <class T, TryPhase Phase>
  auto operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx) const
      -> void {
    (*this)(ctx);
  }
  template <class T, TryPhase Phase>
  auto operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx) const
      -> void {
    (*this)(ctx);
  }
};

template <std::size_t N>
struct EntryInput<msgpack::Reader<N>> {
  using Reader = msgpack::Reader<N>;
  using State = typename Reader::state_type;

  template <class Store, class Storage, class Value, class V>
  static auto store_local(Value& value, V&& v) -> bool {
    if constexpr (std::same_as<Store, store::detail::AssignImpl>) {
      value.value() = std::forward<V>(v);
      return true;
    } else if constexpr (std::same_as<Store, store::detail::OnceImpl>) {
      if (value.value().has_value()) return false;
      value.value().emplace(std::forward<V>(v));
      return true;
    }
    return false;
  }

  template <bool Once, class Slot>
  static HOSQ_ALWAYS_INLINE auto read_owned_string(
      Slot& slot, const unsigned char*& p, const unsigned char* end) -> bool {
    std::string_view sv;
    if (!msgpack::detail::read_string_span(p, end, sv)) return false;
    if (::hosq::detail::invalid_utf8_offset(sv) != sv.size()) return false;
    if constexpr (Once) {
      if (slot.has_value()) return false;
      slot.emplace(sv.data(), sv.size());
    } else {
      slot.assign(sv.data(), sv.size());
    }
    return true;
  }

  template <class Value>
  static HOSQ_ALWAYS_INLINE auto try_decode_local(Value& value,
                                                  const unsigned char*& p,
                                                  const unsigned char* end,
                                                  std::size_t depth) -> bool {
    using Dec = typename Value::decoder_type;
    using Storage = typename Value::storage_type;
    if constexpr (::hosq::detail::IsOwnedTypedStringPipeline<Dec>::value) {
      return read_owned_string<
          ::hosq::detail::IsOwnedTypedStringPipeline<Dec>::is_once>(
          value.value(), p, end);
    } else if constexpr (::hosq::detail::TypedNumArrayPipelineInfo<Dec>::value) {
      using ArrayInfo = ::hosq::detail::TypedNumArrayPipelineInfo<Dec>;
      using ElemT = typename ArrayInfo::info::elem_type;
      constexpr bool is_float = ArrayInfo::info::floating;
      if (depth >= N || p >= end) return false;
      const unsigned m = *p;
      std::uint64_t len = 0;
      const unsigned char* cur = p;
      if (m >= 0x90 && m <= 0x9f) {
        len = m & 15;
        ++cur;
      } else if (m == 0xdc) {
        if (end - cur < 3) return false;
        len = msgpack::detail::load_be(cur + 1, 2);
        cur += 3;
      } else if (m == 0xdd) {
        if (end - cur < 5) return false;
        len = msgpack::detail::load_be(cur + 1, 4);
        cur += 5;
      } else {
        return false;
      }
      if (len > static_cast<std::uint64_t>(end - cur)) return false;
      if (len == 0) {
        if constexpr (ArrayInfo::is_once) {
          if (value.value().has_value()) return false;
          value.value().emplace();
        } else {
          value.value() = std::vector<ElemT>{};
        }
        p = cur;
        return true;
      }
      // A fixarray carries at most fifteen values. Decode into uninitialized
      // local storage before constructing one exact allocation: vector::resize
      // would zero every slot, only for the parser to overwrite it.
      if constexpr ((is_float && std::same_as<ElemT, double>) ||
                    (!is_float && std::integral<ElemT> &&
                     !std::same_as<ElemT, bool>)) {
        if (m >= 0x90 && m <= 0x9f) {
          std::array<ElemT, 15> decoded;
          const auto n = static_cast<std::size_t>(len);
          if (n <= static_cast<std::size_t>(end - cur) / 9) {
            cur = msgpack::detail::read_fixed_array_items<is_float, false>(
                cur, end, decoded.data(), decoded.data() + n);
          } else {
            cur = msgpack::detail::read_fixed_array_items<is_float, true>(
                cur, end, decoded.data(), decoded.data() + n);
          }
          if (!cur) return false;
          if constexpr (ArrayInfo::is_once) {
            if (value.value().has_value()) return false;
            value.value().emplace(decoded.data(), decoded.data() + n);
          } else
            value.value() =
                std::vector<ElemT>(decoded.data(), decoded.data() + n);
          p = cur;
          return true;
        }
      }
      constexpr std::size_t eager_byte_limit = std::size_t{1024} * 1024;
      if constexpr (!is_float && std::same_as<ElemT, std::int32_t>) {
        if (len <= eager_byte_limit / sizeof(ElemT)) {
          const auto count = static_cast<std::size_t>(len);
          if constexpr (ArrayInfo::is_once) {
            auto& slot = value.value();
            // Replay an occupied field so integer errors still take precedence
            // over duplicate-member errors.
            if (slot.has_value()) return false;
            auto& vec = slot.emplace(count);
            cur = msgpack::detail::read_int32_vector(cur, end, vec);
            if (cur == nullptr) {
              slot.reset();
              return false;
            }
            p = cur;
            return true;
          } else {
            auto& vec = value.value();
            // Rollback can discard a new allocation only when there was no
            // prior capacity or data pointer to preserve.
            if (vec.capacity() == 0 && vec.data() == nullptr) {
              vec.resize(count);
              cur = msgpack::detail::read_int32_vector(cur, end, vec);
              if (cur == nullptr) {
                std::vector<ElemT>{}.swap(vec);
                return false;
              }
              p = cur;
              return true;
            }
          }
        }
      }
      std::vector<ElemT> vec;
      if (len <= eager_byte_limit / sizeof(ElemT)) {
        if constexpr (!is_float && std::same_as<ElemT, std::int32_t>) {
          vec.resize(static_cast<std::size_t>(len));
          cur = msgpack::detail::read_int32_vector(cur, end, vec);
          if (cur == nullptr) return false;
        } else if constexpr (is_float && std::same_as<ElemT, double>) {
          vec.resize(static_cast<std::size_t>(len));
          if (!msgpack::detail::read_double_vector(cur, end, vec)) return false;
        } else {
          vec.resize(static_cast<std::size_t>(len));
          for (auto& v : vec)
            if (!msgpack::detail::read_typed_array_element<is_float>(cur, end,
                                                                     v))
              return false;
        }
      } else {
        vec.reserve(static_cast<std::size_t>(len));
        for (std::uint64_t i = 0; i < len; ++i) {
          ElemT v{};
          if (!msgpack::detail::read_typed_array_element<is_float>(cur, end, v))
            return false;
          vec.push_back(v);
        }
      }
      if constexpr (ArrayInfo::is_once) {
        if (value.value().has_value()) return false;
        value.value().emplace(std::move(vec));
      } else {
        value.value() = std::move(vec);
      }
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
          if (!msgpack::detail::read_int_local(p, end, v)) return false;
          value.value() = v;
          return true;
        } else if constexpr (std::same_as<Storage, double>) {
          double v{};
          if (!msgpack::detail::read_double_local(p, end, v)) return false;
          value.value() = v;
          return true;
        }
      }
    }
    if constexpr (std::same_as<Dec, Pipeline<scan::detail::ScanScalar{},
                                             decode::detail::StringViewImpl{},
                                             store::detail::AssignImpl{}>>) {
      std::string_view sv;
      if (!msgpack::detail::read_string_span(p, end, sv)) return false;
      value.value() = sv;
      return true;
    } else if constexpr (std::same_as<Dec,
                                      Pipeline<scan::detail::ScanScalar{},
                                               decode::detail::BooleanImpl{},
                                               store::detail::AssignImpl{}>>) {
      if (p >= end || (*p != 0xc2 && *p != 0xc3)) return false;
      value.value() = (*p++ == 0xc3);
      return true;
    } else if constexpr (requires { typename Storage::value_type; }) {
      using Inner = typename Storage::value_type;
      if constexpr (std::integral<Inner> && !std::same_as<Inner, bool>) {
        if constexpr (std::same_as<Dec, Pipeline<scan::detail::ScanScalar{},
                                                 decode::detail::TypedNumberImpl<
                                                     Inner, false>{},
                                                 store::detail::OnceImpl{}>>) {
          Inner v{};
          if (!msgpack::detail::read_int_local(p, end, v)) return false;
          return store_local<store::detail::OnceImpl, Storage>(value, v);
        }
      }
      if constexpr (std::same_as<
                        Dec,
                        Pipeline<scan::detail::ScanScalar{},
                                 decode::detail::TypedNumberImpl<double, true>{},
                                 store::detail::OnceImpl{}>>) {
        double v{};
        if (!msgpack::detail::read_double_local(p, end, v)) return false;
        return store_local<store::detail::OnceImpl, Storage>(value, v);
      } else if constexpr (std::same_as<Dec,
                                        Pipeline<scan::detail::ScanScalar{},
                                                 decode::detail::ScalarCodecImpl<
                                                     std::string>{},
                                                 store::detail::OnceImpl{}>>) {
        return read_owned_string<true>(value.value(), p, end);
      } else if constexpr (std::same_as<
                               Dec, Pipeline<scan::detail::ScanScalar{},
                                             decode::detail::TypedBooleanImpl{},
                                             store::detail::OnceImpl{}>>) {
        if (p >= end || (*p != 0xc2 && *p != 0xc3)) return false;
        return store_local<store::detail::OnceImpl, Storage>(value,
                                                             *p++ == 0xc3);
      } else if constexpr (std::same_as<Dec,
                                        Pipeline<scan::detail::ScanScalar{},
                                                 decode::detail::ScalarCodecImpl<
                                                     std::nullptr_t>{},
                                                 store::detail::OnceImpl{}>>) {
        if (p >= end || *p != 0xc0) return false;
        ++p;
        return store_local<store::detail::OnceImpl, Storage>(value, nullptr);
      }
    }
    return false;
  }

  // Small schemas with distinct initial bytes need no index table or second
  // dispatch. Full comparison still verifies every byte of the key.
  template <class... Entries>
  static consteval auto distinct_short_keys() -> bool {
    if constexpr (sizeof...(Entries) == 0 || sizeof...(Entries) > 12)
      return false;
    std::array<bool, 256> seen{};
    constexpr std::array<std::string_view, sizeof...(Entries)> keys{
        ::hosq::detail::try_base_t<Entries>::key_literal.view()...};
    for (const auto key : keys) {
      if (key.empty() || key.size() > 31) return false;
      const auto c = static_cast<unsigned char>(key.front());
      if (seen[c]) return false;
      seen[c] = true;
    }
    return true;
  }

  template <StringLiteral Key>
  static HOSQ_ALWAYS_INLINE auto short_key_equal(std::string_view key) -> bool {
    constexpr auto target = Key.view();
    return key.front() == target.front() && key.size() == target.size() &&
           std::memcmp(key.data() + 1, target.data() + 1, target.size() - 1) ==
               0;
  }

  template <class Ctx, class Value>
  static HOSQ_COLD_NOINLINE auto decode_projected_value(Value& val,
                                                        Reader& reader, State& s)
      -> bool {
    if (!reader.next_token(s)) return false;
    if constexpr (std::is_void_v<typename Value::storage_type>) {
      Ctx ctx{reader, s};
      val.decode(ctx);
    } else {
      Ctx ctx{val.value(), reader, s};
      val.decode(ctx);
    }
    return !s.failure;
  }

  template <bool SkipUnknown = true, class... Entries>
  auto decode_projection_members(std::tuple<Entries&...>& entries,
                                 Reader& reader, State& s) const -> bool {
    if (s.failure || s.frames.empty() ||
        s.frames.back().end != TokenType::ObjectEnd)
      return false;
    const auto* base = reinterpret_cast<const unsigned char*>(s.input.data());
    const auto* p = base + s.pos;
    const auto* end = base + s.input.size();
    std::uint64_t rem = s.frames.back().remaining;
    bool ok = true;
    auto depth = s.frames.size();

    auto member = [&]<std::size_t I>() HOSQ_ALWAYS_INLINE_ATTR {
      auto& item = std::get<I>(entries);
      auto& val = ::hosq::detail::EntryAccess::value_elem(item);
      using Value = std::remove_cvref_t<decltype(val)>;
      using Ctx =
          DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
      if constexpr (std::is_void_v<decltype(val.decode(std::declval<Ctx&>()))>) {
        const auto* cur = p;
        if (try_decode_local(val, cur, end, depth)) {
          p = cur;
          return;
        }
        s.pos = static_cast<std::size_t>(p - base);
        s.frames.back().remaining = rem + 1;
        if (!decode_projected_value<Ctx>(val, reader, s)) {
          ok = false;
          return;
        }
        p = base + s.pos;
        rem = s.frames.back().remaining;
        depth = s.frames.size();
        return;
      }
      ok = false;
    };

    auto match_member = [&](std::string_view key)
                            HOSQ_ALWAYS_INLINE_ATTR -> bool {
      if constexpr (distinct_short_keys<Entries...>()) {
        if (key.empty()) return false;
        return [&]<std::size_t... I>(
                   std::index_sequence<I...>) HOSQ_ALWAYS_INLINE_ATTR {
          return (
              (short_key_equal<::hosq::detail::try_base_t<Entries>::key_literal>(
                   key) &&
               (member.template operator()<I>(), true)) ||
              ...);
        }(std::index_sequence_for<Entries...>{});
      } else {
        auto handlers = [&]<std::size_t... I>(std::index_sequence<I...>) {
          return std::tuple{meta::make_handler<
              ::hosq::detail::try_base_t<Entries>::key_literal>(
              [&]() HOSQ_ALWAYS_INLINE_ATTR {
                member.template operator()<I>();
              })...};
        }(std::index_sequence_for<Entries...>{});
        return meta::match(key, handlers);
      }
    };
    while (rem >= 2) {
      const auto* key_start = p;
      std::string_view key;
      if (!msgpack::detail::read_string_span(p, end, key)) {
        if constexpr (SkipUnknown) {
          p = key_start;
          ErrorCode err = ErrorCode::ok;
          if (!msgpack::detail::skip_items<N>(p, end, 2, s.frames.size(), err)) {
            s.pos = static_cast<std::size_t>(key_start - base);
            s.frames.back().remaining = rem;
            return false;
          }
          rem -= 2;
          continue;
        } else {
          s.pos = static_cast<std::size_t>(key_start - base);
          s.frames.back().remaining = rem;
          return false;
        }
      }
      rem -= 2;
      if (match_member(key)) {
        if (!ok) {
          if (!s.failure) {
            s.pos = static_cast<std::size_t>(key_start - base);
            s.frames.back().remaining = rem + 2;
          }
          return false;
        }
      } else if constexpr (SkipUnknown) {
        ErrorCode err = ErrorCode::ok;
        if (!msgpack::detail::skip_items<N>(p, end, 1, s.frames.size(), err)) {
          s.pos = static_cast<std::size_t>(key_start - base);
          s.frames.back().remaining = rem + 2;
          return false;
        }
      } else {
        s.pos = static_cast<std::size_t>(key_start - base);
        s.frames.back().remaining = rem + 2;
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
    s.frames.back().remaining = rem;
    return false;
  }

  template <class... Entries, class Fallback>
  HOSQ_ALWAYS_INLINE auto decode_ordered_entries(
      std::tuple<Entries&...>& entries, Reader&, State& s,
      Fallback& fallback) const -> bool {
    if (s.failure || s.frames.empty() ||
        s.frames.back().end != TokenType::ObjectEnd)
      return false;
    const auto* base = reinterpret_cast<const unsigned char*>(s.input.data());
    const auto* p = base + s.pos;
    const auto* end = base + s.input.size();
    std::uint64_t rem = s.frames.back().remaining;
    const std::size_t depth = s.frames.size();
    std::size_t consumed = 0;
    auto take_native = [&]<class Entry>(Entry& entry)
                           HOSQ_ALWAYS_INLINE_ATTR -> bool {
      using RawEntry = std::remove_cvref_t<Entry>;
      if constexpr (::hosq::detail::ConstKeyEntryT<RawEntry>) {
        constexpr auto key = RawEntry::key_literal.view();
        const auto* key_start = p;
        bool key_matched = false;
        if constexpr (key.size() <= 31) {
          // Compare the canonical short-string header and contents together.
          static constexpr auto wire_key = [] {
            constexpr auto name = RawEntry::key_literal.view();
            std::array<unsigned char, name.size() + 1> bytes{};
            bytes[0] = static_cast<unsigned char>(0xa0 + name.size());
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
          if (msgpack::detail::read_string_span(p, end, ksv) && ksv == key) {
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
          [&](auto&... entry) { return (take_native(entry) && ...); }, entries);
      rem -= 2 * consumed;
    }
    if (!complete) {
      s.pos = static_cast<std::size_t>(p - base);
      s.frames.back().remaining = rem;
      const auto resume = [&](auto& entry) {
        if (consumed) {
          --consumed;
          return true;
        }
        return fallback(entry) && !s.failure;
      };
      if (!std::apply([&](auto&... entry) { return (resume(entry) && ...); },
                      entries))
        return false;
      rem = s.frames.back().remaining;
      p = base + s.pos;
    }
    if (rem == 0) {
      s.pos = static_cast<std::size_t>(p - base);
      s.frames.pop_back();
      s.token = {s.pos, 0, TokenType::ObjectEnd, 0};
      return true;
    }
    s.pos = static_cast<std::size_t>(p - base);
    s.frames.back().remaining = rem;
    return false;
  }
};
}  // namespace ext
static_assert(ReaderConcept<msgpack::Reader<>>);
}  // namespace hosq
