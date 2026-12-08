#pragma once

#include <array>
#include <string_view>

#include "hosq/bytes_view.hh"
#include "hosq/detail/binary_record_writer.hh"
#include "hosq/detail/buffered_binary_writer.hh"
#include "hosq/detail/byte_data.hh"
#include "hosq/detail/semantic_record_writer.hh"
#include "hosq/dom.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/string_literal.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::msgpack::detail {

using ::hosq::detail::wire_integer::store_be;

}

namespace hosq::msgpack {

template <std::size_t MaxDepth = 64,
          std::size_t MaxOutput = std::numeric_limits<std::size_t>::max()>
class Writer
    : public ::hosq::detail::BufferedBinaryWriter<Writer<MaxDepth, MaxOutput>,
                                                  MaxOutput> {
  using Base = ::hosq::detail::BufferedBinaryWriter<Writer, MaxOutput>;
  using SemanticBase = ::hosq::detail::SemanticWriter<Writer, MaxOutput>;
  using Base::buf_;
  using Base::buf_len_;
  using Base::fail_flushed;
  using Base::flush;
  using Base::logical_size;
  using Base::put_byte;
  using Base::put_bytes;

  struct Frame {
    bool map{};
    bool key = true;
    std::uint64_t count = 0;
    std::size_t header{};
  };

 public:
  explicit Writer(std::string& output);

  template <class Row>
  [[nodiscard]] auto contains_record_output(
      std::span<const Row> rows) const noexcept -> bool;

  template <class Row>
    requires(MaxOutput == std::numeric_limits<std::size_t>::max() &&
             ::hosq::detail::record_encode::is_record<Writer, Row, true>())
  void write_records(std::span<const Row> rows);

  auto check_string_size(std::size_t n) -> bool;

  auto write_string(std::string_view value) -> bool;

  template <StringLiteral Name>
  HOSQ_ALWAYS_INLINE auto write_const_key() -> bool;

  template <std::integral T>
    requires(!std::same_as<T, bool>)
  HOSQ_ALWAYS_INLINE auto write_number(T value) -> bool;

  template <std::floating_point T>
  HOSQ_ALWAYS_INLINE auto write_number(T value) -> bool;

  template <class T>
    requires(std::same_as<T, float> || std::same_as<T, double>)
  auto try_write_real_array(std::span<const T> values) -> bool;

  template <std::integral T>
    requires(!std::same_as<T, bool> && sizeof(T) <= 8)
  HOSQ_ALWAYS_INLINE auto write_number_array(std::span<const T> values) -> bool;

  auto write_boolean(bool value) -> bool;

  auto write_null() -> bool;

  auto write_binary(BytesView value) -> bool;

  auto write_extension(std::int8_t type, BytesView value) -> bool;

  auto write_semantic(const InstantValue& value) -> bool;

  auto write_semantic(const ExtensionValue& value) -> bool;

  auto write_dom(DomView dom) -> bool;

 private:
  // Branchless multi-byte integer encoding for 64-bit values into a buffer
  // with >= 9 writable bytes. Narrower types keep the compact branching path.
  template <std::integral T>
  HOSQ_ALWAYS_INLINE static auto encode_int9(char* buf, T value) noexcept
      -> std::size_t;

  template <std::integral T>
  HOSQ_ALWAYS_INLINE static auto encode_integer(char* buf, T value)
      -> std::size_t;

  template <std::integral T>
  HOSQ_ALWAYS_INLINE auto put_integer(T value) -> bool;

  using Base::output_;
  friend struct ::hosq::detail::binary_record::Cursor<Writer>;
  friend SemanticBase;

  HOSQ_ALWAYS_INLINE void write_structure(TokenType type);

 private:
  HOSQ_COLD_NOINLINE auto patch_large_header(Frame frame, bool map) -> bool;

  auto write_string_unaliased(std::string_view value) -> bool;

  auto write_extension_unaliased(std::int8_t type, std::string_view sv) -> bool;

  auto before_value() -> bool;

  auto after_value() -> bool;

  auto sized_marker(unsigned base, std::size_t n) -> bool;

  std::array<Frame, MaxDepth> frames_;
  std::size_t depth_ = 0;
  bool root_ = false;
};

}  // namespace hosq::msgpack

namespace hosq {

template <std::size_t D, std::size_t O>
struct WriterTraits<msgpack::Writer<D, O>> {
  using native_record_traits = WriterTraits;
  static constexpr Format format = Format::msgpack;
  static constexpr bool is_binary_format = true;

  template <StringLiteral Name>
  static HOSQ_ALWAYS_INLINE auto write_key(msgpack::Writer<D, O>& writer)
      -> bool;
};

static_assert(WriterConcept<msgpack::Writer<>>);

}  // namespace hosq

namespace hosq::ext {

template <std::size_t D, auto Step>
  requires ::hosq::detail::semantic_record::RecordStep<
      std::remove_cvref_t<decltype(Step)>>
struct EncodePipeline<msgpack::Writer<D>, Pipeline<Step>>
    : ::hosq::detail::semantic_record::EncodeStep<msgpack::Writer<D>, Step> {
  using default_pipeline = EncodePipeline;
};

template <std::size_t D, std::size_t O>
struct EncodeDom<msgpack::Writer<D, O>> {
  auto operator()(DomView dom, msgpack::Writer<D, O>& writer) const -> bool;
};

}  // namespace hosq::ext

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::msgpack {

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline Writer<MaxDepth, MaxOutput>::Writer(std::string& output) : Base(output) {}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <class Row>
auto Writer<MaxDepth, MaxOutput>::contains_record_output(
    std::span<const Row> rows) const noexcept -> bool {
  return ::hosq::detail::record_encode::rows_contain_output(this->output_, rows);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <class Row>
  requires(MaxOutput == std::numeric_limits<std::size_t>::max() &&
           ::hosq::detail::record_encode::is_record<Writer<MaxDepth, MaxOutput>,
                                                    Row, true>())
void Writer<MaxDepth, MaxOutput>::write_records(std::span<const Row> rows) {
  ::hosq::detail::binary_record::Cursor<Writer>::template write<MaxDepth>(*this,
                                                                          rows);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::check_string_size(std::size_t n)
    -> bool {
  if (n > 0xffffffffULL || n > MaxOutput)
    return fail_flushed(ErrorCode::output_too_large,
                        "MessagePack string length exceeds uint32/output limit");
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_string(std::string_view value)
    -> bool {
  if (!this->ready() || !this->valid_string(value) || !before_value())
    return false;
  if (this->aliases_output(value)) [[unlikely]] {
    const std::string copy(value);
    return write_string_unaliased(copy);
  }
  return write_string_unaliased(value);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <StringLiteral Name>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_const_key() -> bool {
  constexpr auto view = Name.view();
  if (!this->ready() || !check_string_size(view.size()) || !before_value())
      [[unlikely]]
    return false;
  if constexpr (::hosq::detail::invalid_utf8_offset(view) != view.size()) {
    return fail_flushed(ErrorCode::invalid_utf8,
                        "writer string must be valid UTF-8");
  }
  if constexpr (view.size() <= 31) {
    static constexpr auto kEncoded = []() -> auto {
      constexpr auto v = Name.view();
      std::array<char, 1 + v.size()> buf{};
      buf[0] = static_cast<char>(0xa0 + v.size());
      for (std::size_t i = 0; i < v.size(); ++i) buf[1 + i] = v[i];
      return buf;
    }();
    if (!put_bytes(kEncoded.data(), kEncoded.size())) [[unlikely]]
      return false;
    return after_value();
  }
  return write_string_unaliased(view);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
  requires(!std::same_as<T, bool>)
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_number(T value)
    -> bool {
  if (!this->ready() || !before_value()) [[unlikely]]
    return false;
  if constexpr (sizeof(T) > 8)
    return fail_flushed(
        ErrorCode::unsupported_type,
        "MessagePack integers wider than 64 bits are unsupported");
  return put_integer(value) && after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::floating_point T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_number(T value)
    -> bool {
  if (!this->ready() || !before_value()) [[unlikely]]
    return false;
  if constexpr (std::same_as<T, float>) {
    std::array<char, 5> buf{};
    buf[0] = static_cast<char>(0xca);
    detail::store_be(buf.data() + 1, std::bit_cast<std::uint32_t>(value));
    if (!put_bytes(buf.data(), 5)) [[unlikely]]
      return false;
  } else {
    double converted{};
    if (!this->binary_double(value, converted)) [[unlikely]] {
      flush();
      return false;
    }
    std::array<char, 9> buf{};
    buf[0] = static_cast<char>(0xcb);
    detail::store_be(buf.data() + 1, std::bit_cast<std::uint64_t>(converted));
    if (!put_bytes(buf.data(), 9)) [[unlikely]]
      return false;
  }
  return after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <class T>
  requires(std::same_as<T, float> || std::same_as<T, double>)
auto Writer<MaxDepth, MaxOutput>::try_write_real_array(std::span<const T> values)
    -> bool {
  // The shortest array header and all IEEE payloads fit in one run.
  // A limit or unusual container falls through before changing state.
  if (depth_ >= MaxDepth || values.size() > 15) return false;
  constexpr auto width = 1 + sizeof(T);
  const auto bytes = 1 + width * values.size();
  const auto limit = std::min(MaxOutput, this->output_.max_size());
  if (bytes > buf_.size() - buf_len_ || logical_size() > limit ||
      bytes > limit - logical_size())
    return false;
  if (!this->ready() || !before_value()) return true;
  auto* dst = buf_.data() + buf_len_;
  *dst++ = static_cast<char>(0x90 + values.size());
  for (T item : values) {
    if constexpr (std::same_as<T, float>) {
      *dst++ = static_cast<char>(0xca);
      detail::store_be(dst, std::bit_cast<std::uint32_t>(item));
    } else {
      *dst++ = static_cast<char>(0xcb);
      detail::store_be(dst, std::bit_cast<std::uint64_t>(item));
    }
    dst += sizeof(T);
  }
  buf_len_ += bytes;
  (void)after_value();
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
  requires(!std::same_as<T, bool> && sizeof(T) <= 8)
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_number_array(
    std::span<const T> values) -> bool {
  if (!this->ready() || !before_value()) [[unlikely]]
    return false;
  if (depth_ >= MaxDepth) [[unlikely]]
    return fail_flushed(ErrorCode::depth_limit_exceeded,
                        "MessagePack writer depth");
  const std::size_t n = values.size();
  if (n > 0xffffffffULL) [[unlikely]]
    return fail_flushed(ErrorCode::output_too_large,
                        "MessagePack container count exceeds uint32");
  if (n <= 15) [[likely]] {
    if (!put_byte(0x90 + n)) return false;
  } else if (n <= 65535) {
    std::array<char, 3> hdr{};
    hdr[0] = static_cast<char>(0xdc);
    detail::store_be(hdr.data() + 1, static_cast<std::uint16_t>(n));
    if (!put_bytes(hdr.data(), 3)) return false;
  } else {
    std::array<char, 5> hdr{};
    hdr[0] = static_cast<char>(0xdd);
    detail::store_be(hdr.data() + 1, static_cast<std::uint32_t>(n));
    if (!put_bytes(hdr.data(), 5)) return false;
  }
  if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
    if (n <= (buf_.size() - buf_len_) / 9) {
      auto* dst = buf_.data() + buf_len_;
      for (T value : values) dst += encode_int9(dst, value);
      buf_len_ = static_cast<std::size_t>(dst - buf_.data());
      return after_value();
    }
  }
  for (T value : values)
    if (!put_integer(value)) [[unlikely]]
      return false;
  return after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_boolean(bool value) -> bool {
  return this->ready() && before_value() && put_byte(value ? 0xc3 : 0xc2) &&
         after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_null() -> bool {
  return this->ready() && before_value() && put_byte(0xc0) && after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_binary(BytesView value) -> bool {
  if (!this->ready() || !check_string_size(value.size()) || !before_value())
    return false;
  const auto sv = value.as_string_view();
  if (this->aliases_output(sv)) [[unlikely]] {
    const std::string copy(sv);
    return sized_marker(0xc4, copy.size()) &&
           put_bytes(copy.data(), copy.size()) && after_value();
  }
  return sized_marker(0xc4, sv.size()) && put_bytes(sv.data(), sv.size()) &&
         after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_extension(std::int8_t type,
                                                         BytesView value)
    -> bool {
  if (!this->ready() || !check_string_size(value.size()) || !before_value())
    return false;
  const auto sv = value.as_string_view();
  if (this->aliases_output(sv)) [[unlikely]] {
    const std::string copy(sv);
    return write_extension_unaliased(type, copy);
  }
  return write_extension_unaliased(type, sv);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_semantic(
    const InstantValue& value) -> bool {
  if (!this->ready()) return false;
  if (value.nanoseconds >= 1000000000)
    return this->fail(ErrorCode::out_of_range,
                      "MessagePack timestamp nanoseconds exceed 999999999");
  std::array<std::uint8_t, 12> payload{};
  auto put = [&](std::uint64_t bits, unsigned start, unsigned width) -> auto {
    for (unsigned i = 0; i < width; ++i)
      payload[start + i] =
          static_cast<std::uint8_t>(bits >> (8 * (width - i - 1)));
  };
  unsigned size{};
  if (value.seconds >= 0 && value.seconds <= 0xffffffffLL &&
      value.nanoseconds == 0) {
    size = 4;
    put(static_cast<std::uint64_t>(value.seconds), 0, 4);
  } else if (value.seconds >= 0 && value.seconds <= 0x3ffffffffLL) {
    size = 8;
    put((std::uint64_t{value.nanoseconds} << 34) |
            static_cast<std::uint64_t>(value.seconds),
        0, 8);
  } else {
    size = 12;
    put(value.nanoseconds, 0, 4);
    put(static_cast<std::uint64_t>(value.seconds), 4, 8);
  }
  return write_extension(-1, BytesView(payload.data(), size));
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_semantic(
    const ExtensionValue& value) -> bool {
  if (!this->ready()) return false;
  if (value.type == -1) {
    const auto size = value.payload.size();
    if (size != 4 && size != 8 && size != 12)
      return this->fail(ErrorCode::invalid_length,
                        "MessagePack timestamp requires 4, 8, or 12 bytes");
    if (size != 4) {
      std::uint32_t nanos = 0;
      for (unsigned i = 0; i < 4; ++i)
        nanos = (nanos << 8) | std::to_integer<std::uint8_t>(value.payload[i]);
      if (size == 8) nanos >>= 2;
      if (nanos >= 1000000000)
        return this->fail(ErrorCode::out_of_range,
                          "MessagePack timestamp nanoseconds exceed 999999999");
    }
  }
  return write_extension(
      value.type, BytesView(::hosq::detail::byte_data(value.payload.data()),
                            value.payload.size()));
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::encode_int9(
    char* buf, T value) noexcept -> std::size_t {
  if constexpr (sizeof(T) == 8 && std::endian::native == std::endian::little) {
    const auto bits = static_cast<std::uint64_t>(value);
    if constexpr (std::is_signed_v<T>) {
      if (value >= -32 && value <= 127) {
        buf[0] = static_cast<char>(static_cast<unsigned char>(value));
        return 1u;
      }
      const bool neg = value < 0;
      const std::uint64_t mag = neg ? ~bits : bits;
      const unsigned k =
          static_cast<unsigned>(mag > (neg ? 0x7fULL : 0xffULL)) +
          static_cast<unsigned>(mag > (neg ? 0x7fffULL : 0xffffULL)) +
          static_cast<unsigned>(mag > (neg ? 0x7fffffffULL : 0xffffffffULL));
      const unsigned n = 1u << k;
      buf[0] = static_cast<char>((neg ? 0xd0u : 0xccu) + k);
      const std::uint64_t payload =
          ::hosq::detail::wire_integer::reverse(bits) >> (64u - 8u * n);
      std::memcpy(buf + 1, &payload, 8);
      return 1u + n;
    } else {
      if (bits <= 127ULL) {
        buf[0] = static_cast<char>(bits);
        return 1u;
      }
      const unsigned k = static_cast<unsigned>(bits > 0xffULL) +
                         static_cast<unsigned>(bits > 0xffffULL) +
                         static_cast<unsigned>(bits > 0xffffffffULL);
      const unsigned n = 1u << k;
      buf[0] = static_cast<char>(0xccu + k);
      const std::uint64_t payload =
          ::hosq::detail::wire_integer::reverse(bits) >> (64u - 8u * n);
      std::memcpy(buf + 1, &payload, 8);
      return 1u + n;
    }
  } else {
    return encode_integer(buf, value);
  }
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::encode_integer(char* buf,
                                                                    T value)
    -> std::size_t {
  std::size_t len = 0;
  if constexpr (std::is_signed_v<T>) {
    if (value < 0) {
      const auto v = static_cast<std::int64_t>(+value);
      if (v >= -32) {
        buf[0] = static_cast<char>(static_cast<unsigned char>(v));
        len = 1;
      } else if (v >= -128) {
        buf[0] = static_cast<char>(0xd0);
        buf[1] = static_cast<char>(static_cast<std::int8_t>(v));
        len = 2;
      } else if (v >= -32768) {
        buf[0] = static_cast<char>(0xd1);
        detail::store_be(buf + 1, static_cast<std::uint16_t>(v));
        len = 3;
      } else if (v >= std::numeric_limits<std::int32_t>::min()) {
        buf[0] = static_cast<char>(0xd2);
        detail::store_be(buf + 1, static_cast<std::uint32_t>(v));
        len = 5;
      } else {
        buf[0] = static_cast<char>(0xd3);
        detail::store_be(buf + 1, static_cast<std::uint64_t>(v));
        len = 9;
      }
      return len;
    }
  }
  const auto v = static_cast<std::uint64_t>(+value);
  if (v <= 127) {
    buf[0] = static_cast<char>(v);
    len = 1;
  } else if (v <= 255) {
    buf[0] = static_cast<char>(0xcc);
    buf[1] = static_cast<char>(v);
    len = 2;
  } else if (v <= 65535) {
    buf[0] = static_cast<char>(0xcd);
    detail::store_be(buf + 1, static_cast<std::uint16_t>(v));
    len = 3;
  } else if (v <= 0xffffffffULL) {
    buf[0] = static_cast<char>(0xce);
    detail::store_be(buf + 1, static_cast<std::uint32_t>(v));
    len = 5;
  } else {
    buf[0] = static_cast<char>(0xcf);
    detail::store_be<std::uint64_t>(buf + 1, v);
    len = 9;
  }
  return len;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::put_integer(T value)
    -> bool {
  if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
    if (buf_.size() - buf_len_ >= 9) [[likely]] {
      buf_len_ += encode_int9(buf_.data() + buf_len_, value);
      return true;
    }
  }
  std::array<char, 9> tmp{};
  const auto size = encode_int9(tmp.data(), value);
  return put_bytes(tmp.data(), size);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE void Writer<MaxDepth, MaxOutput>::write_structure(
    TokenType type) {
  if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
    if (depth_ >= MaxDepth) [[unlikely]] {
      (void)fail_flushed(ErrorCode::depth_limit_exceeded,
                         "MessagePack writer depth");
      return;
    }
    if (!before_value()) [[unlikely]]
      return;
    const bool map = type == TokenType::ObjectBegin;
    const auto start = logical_size();
    if (!put_byte(map ? 0x80 : 0x90)) [[unlikely]]
      return;
    frames_[depth_++] = Frame{map, true, 0, start};
    return;
  }
  if (type == TokenType::ObjectEnd || type == TokenType::ArrayEnd) {
    const bool map = type == TokenType::ObjectEnd;
    if (depth_ == 0 || frames_[depth_ - 1].map != map ||
        (map && !frames_[depth_ - 1].key)) [[unlikely]] {
      (void)fail_flushed(ErrorCode::invalid_state,
                         "mismatched or incomplete MessagePack container");
      return;
    }
    const auto frame = frames_[--depth_];
    if (frame.count <= 15) [[likely]] {
      const char marker = static_cast<char>((map ? 0x80 : 0x90) + frame.count);
      if (frame.header >= this->output_.size()) [[likely]] {
        buf_[frame.header - this->output_.size()] = marker;
      } else {
        this->output_[frame.header] = marker;
      }
    } else {
      if (!patch_large_header(frame, map)) return;
    }
    (void)after_value();
    return;
  }
  if (type == TokenType::End) {
    if (depth_ != 0 || !root_) [[unlikely]] {
      (void)fail_flushed(ErrorCode::invalid_state,
                         "unfinished MessagePack document");
      return;
    }
    flush();
    this->finished_ = true;
    return;
  }
  (void)fail_flushed(ErrorCode::invalid_token,
                     "unexpected MessagePack writer token");
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_COLD_NOINLINE inline auto Writer<MaxDepth, MaxOutput>::patch_large_header(
    Frame frame, bool map) -> bool {
  flush();
  const unsigned n = frame.count <= 65535 ? 2 : 4;
  std::array<char, 5> header{};
  header[0] =
      static_cast<char>(map ? (n == 2 ? 0xde : 0xdf) : (n == 2 ? 0xdc : 0xdd));
  for (unsigned i = 0; i < n; ++i)
    header[1 + i] = static_cast<char>(frame.count >> (8 * (n - i - 1)));
  if (!this->room(n)) return false;
  this->output_.replace(frame.header, 1, header.data(), 1 + n);
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_string_unaliased(
    std::string_view value) -> bool {
  if (value.size() <= 31) {
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      if (buf_.size() - buf_len_ >= 1 + value.size()) [[likely]] {
        buf_[buf_len_++] = static_cast<char>(0xa0 + value.size());
        if (!value.empty())
          std::memcpy(buf_.data() + buf_len_, value.data(), value.size());
        buf_len_ += value.size();
        return after_value();
      }
    }
    std::array<char, 32> buf{};
    buf[0] = static_cast<char>(0xa0 + value.size());
    if (!value.empty()) std::memcpy(buf.data() + 1, value.data(), value.size());
    if (!put_bytes(buf.data(), 1 + value.size())) return false;
    return after_value();
  }
  return sized_marker(0xd9, value.size()) &&
         put_bytes(value.data(), value.size()) && after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_extension_unaliased(
    std::int8_t type, std::string_view sv) -> bool {
  unsigned fixed = 0;
  switch (sv.size()) {
    case 1:
      fixed = 0xd4;
      break;
    case 2:
      fixed = 0xd5;
      break;
    case 4:
      fixed = 0xd6;
      break;
    case 8:
      fixed = 0xd7;
      break;
    case 16:
      fixed = 0xd8;
      break;
    default:
      break;
  }
  if (fixed) {
    if (!put_byte(fixed)) return false;
  } else if (!sized_marker(0xc7, sv.size()))
    return false;
  return put_byte(static_cast<unsigned char>(type)) &&
         put_bytes(sv.data(), sv.size()) && after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::before_value() -> bool {
  if (depth_ == 0 && root_)
    return fail_flushed(ErrorCode::invalid_state,
                        "MessagePack root already written");
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::after_value() -> bool {
  if (depth_ == 0) {
    flush();
    root_ = true;
    return true;
  }
  auto& f = frames_[depth_ - 1];
  if (f.map) {
    f.key = !f.key;
    if (!f.key) return true;
  }
  if (f.count == 0xffffffffULL)
    return fail_flushed(ErrorCode::output_too_large,
                        "MessagePack container count exceeds uint32");
  ++f.count;
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::sized_marker(unsigned base,
                                                      std::size_t n) -> bool {
  std::array<char, 5> buf{};
  std::size_t len = 0;
  if (n <= 255) {
    buf[0] = static_cast<char>(base);
    buf[1] = static_cast<char>(n);
    len = 2;
  } else if (n <= 65535) {
    buf[0] = static_cast<char>(base + 1);
    detail::store_be(buf.data() + 1, static_cast<std::uint16_t>(n));
    len = 3;
  } else {
    buf[0] = static_cast<char>(base + 2);
    detail::store_be(buf.data() + 1, static_cast<std::uint32_t>(n));
    len = 5;
  }
  return put_bytes(buf.data(), len);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_dom(DomView dom) -> bool {
  if constexpr (MaxOutput != std::numeric_limits<std::size_t>::max()) {
    return ::hosq::detail::encode_dom_node(dom, *this);
  }
  if (dom.empty() || !this->ready()) [[unlikely]]
    return ::hosq::detail::encode_dom_node(dom, *this);
  if (depth_ == 0 && root_) [[unlikely]]
    return ::hosq::detail::encode_dom_node(dom, *this);

  const auto nodes = ::hosq::detail::DomInternalAccess::nodes(dom);
  const auto arena = ::hosq::detail::DomInternalAccess::arena(dom);
  if (this->aliases_output(arena)) [[unlikely]]
    return ::hosq::detail::encode_dom_node(dom, *this);

  flush();
  const std::size_t start = output_.size();

  // Exact worst-case bound: each node emits at most 9 bytes + arena payload.
  const std::size_t max_bytes = start + arena.size() + nodes.size() * 9 + 16;
  if (max_bytes > output_.max_size()) [[unlikely]]
    return ::hosq::detail::encode_dom_node(dom, *this);
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  output_.resize_and_overwrite(
      max_bytes, [](char*, std::size_t n) noexcept -> std::size_t { return n; });
#else
  output_.resize(max_bytes);
#endif
  char* cur = output_.data() + start;

  auto put_str = [](char*& p, const char* data,
                    std::size_t len) noexcept -> auto {
    if (len <= 31) [[likely]] {
      *p++ = static_cast<char>(0xa0u | len);
    } else if (len <= 0xffu) {
      *p++ = static_cast<char>(0xd9);
      *p++ = static_cast<char>(len);
    } else if (len <= 0xffffu) {
      *p++ = static_cast<char>(0xda);
      detail::store_be(p, static_cast<std::uint16_t>(len));
      p += 2;
    } else {
      *p++ = static_cast<char>(0xdb);
      detail::store_be(p, static_cast<std::uint32_t>(len));
      p += 4;
    }
    if (len != 0) {
      std::memcpy(p, data, len);
      p += len;
    }
  };

  auto emit = [&](auto&& self, std::size_t idx, std::size_t cur_depth,
                  char*& p) -> bool {
    const auto& n = nodes[idx];
    switch (n.kind) {
      case DomKind::Null:
        *p++ = static_cast<char>(0xc0);
        return true;
      case DomKind::Bool:
        *p++ = static_cast<char>(n.aux != 0 ? 0xc3 : 0xc2);
        return true;
      case DomKind::Int64: {
        const auto v = std::bit_cast<std::int64_t>(n.payload);
        if (v >= -32 && v <= 127) [[likely]] {
          *p++ = static_cast<char>(v);
        } else {
          p += encode_int9(p, v);
        }
        return true;
      }
      case DomKind::Uint64:
        p += encode_int9(p, n.payload);
        return true;
      case DomKind::Double:
        *p++ = static_cast<char>(0xcb);
        detail::store_be<std::uint64_t>(p, n.payload);
        p += 8;
        return true;
      case DomKind::String: {
        const auto s = ::hosq::detail::dom_string_at(arena, n);
        put_str(p, s.data(), s.size());
        return true;
      }
      case DomKind::Binary: {
        const std::size_t len = n.count;
        if (len <= 0xffu) {
          *p++ = static_cast<char>(0xc4);
          *p++ = static_cast<char>(len);
        } else if (len <= 0xffffu) {
          *p++ = static_cast<char>(0xc5);
          detail::store_be(p, static_cast<std::uint16_t>(len));
          p += 2;
        } else {
          *p++ = static_cast<char>(0xc6);
          detail::store_be(p, static_cast<std::uint32_t>(len));
          p += 4;
        }
        if (len != 0) {
          std::memcpy(p, arena.data() + n.payload, len);
          p += len;
        }
        return true;
      }
      case DomKind::Array: {
        if (cur_depth >= MaxDepth) [[unlikely]]
          return false;
        if (n.count <= 15) {
          *p++ = static_cast<char>(0x90u | n.count);
        } else if (n.count <= 0xffffu) {
          *p++ = static_cast<char>(0xdc);
          detail::store_be(p, static_cast<std::uint16_t>(n.count));
          p += 2;
        } else {
          *p++ = static_cast<char>(0xdd);
          detail::store_be(p, static_cast<std::uint32_t>(n.count));
          p += 4;
        }
        for (std::uint32_t pos = ::hosq::detail::dom_first_child(n);
             pos != ::hosq::detail::kDomNullIdx; pos = nodes[pos].next_sibling) {
          if (!self(self, pos, cur_depth + 1, p)) return false;
        }
        return true;
      }
      case DomKind::Object: {
        if (cur_depth >= MaxDepth) [[unlikely]]
          return false;
        if (n.count <= 15) {
          *p++ = static_cast<char>(0x80u | n.count);
        } else if (n.count <= 0xffffu) {
          *p++ = static_cast<char>(0xde);
          detail::store_be(p, static_cast<std::uint16_t>(n.count));
          p += 2;
        } else {
          *p++ = static_cast<char>(0xdf);
          detail::store_be(p, static_cast<std::uint32_t>(n.count));
          p += 4;
        }
        for (std::uint32_t k = ::hosq::detail::dom_first_child(n);
             k != ::hosq::detail::kDomNullIdx;) {
          const std::uint32_t v = nodes[k].next_sibling;
          if (nodes[k].kind == DomKind::String) [[likely]] {
            const auto key = ::hosq::detail::dom_string_at(arena, nodes[k]);
            put_str(p, key.data(), key.size());
          } else if (!self(self, k, cur_depth + 1, p)) {
            return false;
          }
          if (!self(self, v, cur_depth + 1, p)) return false;
          k = nodes[v].next_sibling;
        }
        return true;
      }
      default:
        return false;
    }
  };

  if (!emit(emit, ::hosq::detail::DomInternalAccess::root(dom), depth_, cur)) {
    output_.resize(start);
    return ::hosq::detail::encode_dom_node(dom, *this);
  }
  output_.resize(static_cast<std::size_t>(cur - output_.data()));
  return after_value();
}

}  // namespace hosq::msgpack

namespace hosq {

template <std::size_t D, std::size_t O>
template <StringLiteral Name>
HOSQ_ALWAYS_INLINE auto WriterTraits<msgpack::Writer<D, O>>::write_key(
    msgpack::Writer<D, O>& writer) -> bool {
  return writer.template write_const_key<Name>();
}

namespace ext {

template <std::size_t D, std::size_t O>
auto EncodeDom<msgpack::Writer<D, O>>::operator()(
    DomView dom, msgpack::Writer<D, O>& writer) const -> bool {
  return writer.write_dom(dom);
}

}  // namespace ext

}  // namespace hosq
