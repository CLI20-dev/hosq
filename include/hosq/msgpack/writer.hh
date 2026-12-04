#pragma once

#include <array>

#include "hosq/bytes_view.hh"
#include "hosq/detail/semantic_record_writer.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/string_literal.hh"

namespace hosq::msgpack {
template <std::size_t MaxDepth = 64,
          std::size_t MaxOutput = std::numeric_limits<std::size_t>::max()>
class Writer : public ::hosq::detail::SemanticWriter<Writer<MaxDepth, MaxOutput>,
                                                     MaxOutput> {
  using Base = ::hosq::detail::SemanticWriter<Writer, MaxOutput>;
  struct Frame {
    bool map;
    bool key = true;
    std::uint64_t count = 0;
    std::size_t header;
  };

 public:
  explicit Writer(std::string& output) : Base(output) {}
  ~Writer() { flush(); }
  template <class Row>
  auto contains_record_output(std::span<const Row> rows) const noexcept -> bool {
    if (rows.empty()) return false;
    const auto less = std::less<const void*>{};
    return !less(&this->output_, rows.data()) &&
           less(&this->output_, rows.data() + rows.size());
  }

  // Encode an eligible native record against the uncommitted staging suffix.
  // The ordinary per-field path handles the first row that cannot fit, or
  // diagnoses an invalid value with the original offset and field path.
  template <class Row>
    requires (MaxOutput == std::numeric_limits<std::size_t>::max() &&
              json::compact_detail::is_record<Writer, Row, true>())
  void write_records(std::span<const Row> rows) {
    if (!::hosq::detail::encode_token(*this, TokenType::ArrayBegin)) return;
    for (std::size_t i = 0; i < rows.size(); ++i) {
      if (MaxDepth - depth_ >= 2 && frames_[depth_ - 1].count < 0xffffffffULL &&
          buf_len_ < buf_.size()) {
        auto* const start = buf_.data() + buf_len_;
        if (auto* next =
                append_record(start, buf_.data() + buf_.size(), rows[i])) {
          buf_len_ += static_cast<std::size_t>(next - start);
          ++frames_[depth_ - 1].count;
          continue;
        }
      }
      if (!hosq::encode_at(
              *this, [&] { return PathSegment::element(i); },
              [&] {
                return ::hosq::detail::encode_native_value(rows[i], *this);
              }))
        return;
    }
    (void)::hosq::detail::encode_token(*this, TokenType::ArrayEnd);
  }

  auto check_string_size(std::size_t n) -> bool {
    if (n > 0xffffffffULL || n > MaxOutput)
      return fail_flushed(
          ErrorCode::output_too_large,
          "MessagePack string length exceeds uint32/output limit");
    return true;
  }
  auto write_string(std::string_view value) -> bool {
    if (!this->ready() || !this->valid_string(value) || !before_value())
      return false;
    if (this->aliases_output(value)) [[unlikely]] {
      const std::string copy(value);
      return write_string_unaliased(copy);
    }
    return write_string_unaliased(value);
  }
  template <StringLiteral Name>
  HOSQ_ALWAYS_INLINE auto write_const_key() -> bool {
    constexpr auto view = Name.view();
    if (!this->ready() || !check_string_size(view.size()) || !before_value())
        [[unlikely]]
      return false;
    if constexpr (::hosq::detail::invalid_utf8_offset(view) != view.size()) {
      return fail_flushed(ErrorCode::invalid_utf8,
                          "writer string must be valid UTF-8");
    }
    if constexpr (view.size() <= 31) {
      static constexpr auto kEncoded = []() {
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
  template <std::integral T>
    requires(!std::same_as<T, bool>)
  HOSQ_ALWAYS_INLINE auto write_number(T value) -> bool {
    if (!this->ready() || !before_value()) [[unlikely]]
      return false;
    if constexpr (sizeof(T) > 8)
      return fail_flushed(
          ErrorCode::unsupported_type,
          "MessagePack integers wider than 64 bits are unsupported");
    return put_integer(value) && after_value();
  }
  template <std::floating_point T>
  HOSQ_ALWAYS_INLINE auto write_number(T value) -> bool {
    if (!this->ready() || !before_value()) [[unlikely]]
      return false;
    if constexpr (std::same_as<T, float>) {
      char buf[5];
      buf[0] = static_cast<char>(0xca);
      store_be32(buf + 1, std::bit_cast<std::uint32_t>(value));
      if (!put_bytes(buf, 5)) [[unlikely]]
        return false;
    } else {
      double converted;
      if (!this->binary_double(value, converted)) [[unlikely]] {
        flush();
        return false;
      }
      char buf[9];
      buf[0] = static_cast<char>(0xcb);
      store_be64(buf + 1, std::bit_cast<std::uint64_t>(converted));
      if (!put_bytes(buf, 9)) [[unlikely]]
        return false;
    }
    return after_value();
  }
  template <class T>
    requires(std::same_as<T, float> || std::same_as<T, double>)
  auto try_write_real_array(std::span<const T> values) -> bool {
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
        store_be32(dst, std::bit_cast<std::uint32_t>(item));
      } else {
        *dst++ = static_cast<char>(0xcb);
        store_be64(dst, std::bit_cast<std::uint64_t>(item));
      }
      dst += sizeof(T);
    }
    buf_len_ += bytes;
    (void)after_value();
    return true;
  }
  template <std::integral T>
    requires(!std::same_as<T, bool> && sizeof(T) <= 8)
  HOSQ_ALWAYS_INLINE auto write_number_array(std::span<const T> values) -> bool {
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
      char hdr[3];
      hdr[0] = static_cast<char>(0xdc);
      store_be16(hdr + 1, static_cast<std::uint16_t>(n));
      if (!put_bytes(hdr, 3)) return false;
    } else {
      char hdr[5];
      hdr[0] = static_cast<char>(0xdd);
      store_be32(hdr + 1, static_cast<std::uint32_t>(n));
      if (!put_bytes(hdr, 5)) return false;
    }
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      if (n <= (buf_.size() - buf_len_) / 9) {
        auto* dst = buf_.data() + buf_len_;
        for (T value : values) dst += encode_integer(dst, value);
        buf_len_ = static_cast<std::size_t>(dst - buf_.data());
        return after_value();
      }
    }
    for (T value : values)
      if (!put_integer(value)) [[unlikely]]
        return false;
    return after_value();
  }
  auto write_boolean(bool value) -> bool {
    return this->ready() && before_value() && put_byte(value ? 0xc3 : 0xc2) &&
           after_value();
  }
  auto write_null() -> bool {
    return this->ready() && before_value() && put_byte(0xc0) && after_value();
  }
  auto write_binary(BytesView value) -> bool {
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
  auto write_extension(std::int8_t type, BytesView value) -> bool {
    if (!this->ready() || !check_string_size(value.size()) || !before_value())
      return false;
    const auto sv = value.as_string_view();
    if (this->aliases_output(sv)) [[unlikely]] {
      const std::string copy(sv);
      return write_extension_unaliased(type, copy);
    }
    return write_extension_unaliased(type, sv);
  }
  auto write_semantic(const InstantValue& value) -> bool {
    if (!this->ready()) return false;
    if (value.nanoseconds >= 1000000000)
      return this->fail(ErrorCode::out_of_range,
                        "MessagePack timestamp nanoseconds exceed 999999999");
    std::array<std::uint8_t, 12> payload{};
    auto put = [&](std::uint64_t bits, unsigned start, unsigned width) {
      for (unsigned i = 0; i < width; ++i)
        payload[start + i] =
            static_cast<std::uint8_t>(bits >> (8 * (width - i - 1)));
    };
    unsigned size;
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
  auto write_semantic(const ExtensionValue& value) -> bool {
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
          return this->fail(
              ErrorCode::out_of_range,
              "MessagePack timestamp nanoseconds exceed 999999999");
      }
    }
    return write_extension(
        value.type,
        BytesView(reinterpret_cast<const std::uint8_t*>(value.payload.data()),
                  value.payload.size()));
  }

 private:
  template <std::integral T>
  HOSQ_ALWAYS_INLINE static auto encode_integer(char* buf, T value)
      -> std::size_t {
    std::size_t len = 0;
    if constexpr (std::is_signed_v<T>) {
      if (value < 0) {
        const auto v = static_cast<std::int64_t>(value);
        if (v >= -32) {
          buf[0] = static_cast<char>(static_cast<unsigned char>(v));
          len = 1;
        } else if (v >= -128) {
          buf[0] = static_cast<char>(0xd0);
          buf[1] = static_cast<char>(static_cast<std::int8_t>(v));
          len = 2;
        } else if (v >= -32768) {
          buf[0] = static_cast<char>(0xd1);
          store_be16(buf + 1, static_cast<std::uint16_t>(v));
          len = 3;
        } else if (v >= std::numeric_limits<std::int32_t>::min()) {
          buf[0] = static_cast<char>(0xd2);
          store_be32(buf + 1, static_cast<std::uint32_t>(v));
          len = 5;
        } else {
          buf[0] = static_cast<char>(0xd3);
          store_be64(buf + 1, static_cast<std::uint64_t>(v));
          len = 9;
        }
        return len;
      }
    }
    const auto v = static_cast<std::uint64_t>(value);
    if (v <= 127) {
      buf[0] = static_cast<char>(v);
      len = 1;
    } else if (v <= 255) {
      buf[0] = static_cast<char>(0xcc);
      buf[1] = static_cast<char>(v);
      len = 2;
    } else if (v <= 65535) {
      buf[0] = static_cast<char>(0xcd);
      store_be16(buf + 1, static_cast<std::uint16_t>(v));
      len = 3;
    } else if (v <= 0xffffffffULL) {
      buf[0] = static_cast<char>(0xce);
      store_be32(buf + 1, static_cast<std::uint32_t>(v));
      len = 5;
    } else {
      buf[0] = static_cast<char>(0xcf);
      store_be64(buf + 1, v);
      len = 9;
    }
    return len;
  }
  template <std::integral T>
  HOSQ_ALWAYS_INLINE auto put_integer(T value) -> bool {
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      if (buf_.size() - buf_len_ >= 9) [[likely]] {
        buf_len_ += encode_integer(buf_.data() + buf_len_, value);
        return true;
      }
    }
    char tmp[9];
    const auto size = encode_integer(tmp, value);
    return put_bytes(tmp, size);
  }

  template <class T>
  static HOSQ_ALWAYS_INLINE auto append_record_value(char* out, const char* end,
                                                     const T& v) -> char* {
    if constexpr (::hosq::detail::IsEncodeOptional<T>::value) {
      return v ? append_record_value(out, end, *v) : nullptr;
    } else if constexpr (std::same_as<T, bool>) {
      *out++ = static_cast<char>(v ? 0xc3 : 0xc2);
    } else if constexpr (std::integral<T> && sizeof(T) <= 8) {
      out += encode_integer(out, v);
    } else if constexpr (std::same_as<T, float>) {
      *out++ = static_cast<char>(0xca);
      store_be32(out, std::bit_cast<std::uint32_t>(v));
      out += 4;
    } else if constexpr (std::same_as<T, double>) {
      *out++ = static_cast<char>(0xcb);
      store_be64(out, std::bit_cast<std::uint64_t>(v));
      out += 8;
    } else if constexpr (std::same_as<T, std::string>) {
      if (v.size() > 65535 ||
          v.size() + 3 > static_cast<std::size_t>(end - out) ||
          ::hosq::detail::invalid_utf8_offset(v) != v.size())
        return nullptr;
      if (v.size() <= 31)
        *out++ = static_cast<char>(0xa0 + v.size());
      else if (v.size() <= 255) {
        *out++ = static_cast<char>(0xd9);
        *out++ = static_cast<char>(v.size());
      } else {
        *out++ = static_cast<char>(0xda);
        store_be16(out, static_cast<std::uint16_t>(v.size()));
        out += 2;
      }
      std::memcpy(out, v.data(), v.size());
      out += v.size();
    } else if constexpr (requires { typename T::value_type; }) {
      using Item = typename T::value_type;
      if (v.size() > 65535 ||
          v.size() > (static_cast<std::size_t>(end - out) - 3) / 9)
        return nullptr;
      if (v.size() <= 15)
        *out++ = static_cast<char>(0x90 + v.size());
      else {
        *out++ = static_cast<char>(0xdc);
        store_be16(out, static_cast<std::uint16_t>(v.size()));
        out += 2;
      }
      for (Item x : v) out = append_record_value(out, end, x);
    } else
      return nullptr;
    return out;
  }

  template <class Field>
  static HOSQ_ALWAYS_INLINE auto append_record_field(char*& out, const char* end,
                                                     unsigned& count,
                                                     const Field& f) -> bool {
    using F = json::compact_detail::record_field_t<Field>;
    if constexpr (::hosq::detail::IsOmitAbsentField<F>::value)
      if (!(*f).has_value()) return true;
    constexpr auto key = F::key_literal.view();
    if constexpr (key.size() > 31 ||
                  ::hosq::detail::invalid_utf8_offset(key) != key.size())
      return false;
    if (static_cast<std::size_t>(end - out) < 1 + key.size() + 9) return false;
    *out++ = static_cast<char>(0xa0 + key.size());
    std::memcpy(out, key.data(), key.size());
    out += key.size();
    out = append_record_value(out, end, *f);
    ++count;
    return out != nullptr;
  }
  template <class Row>
  static HOSQ_ALWAYS_INLINE auto append_record(char* start, const char* end,
                                               const Row& row) -> char* {
    auto fields = ::hosq::detail::as_tuple(row);
    if constexpr (std::tuple_size_v<decltype(fields)> > 15) return nullptr;
    auto* out = start + 1;
    unsigned count = 0;
    if (!std::apply(
            [&](const auto&... f) {
              return (append_record_field(out, end, count, f) && ...);
            },
            fields))
      return nullptr;
    *start = static_cast<char>(0x80 + count);
    return out;
  }

  friend Base;
  HOSQ_ALWAYS_INLINE void write_structure(TokenType type) {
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

 private:
  HOSQ_COLD_NOINLINE auto patch_large_header(Frame frame, bool map) -> bool {
    flush();
    const unsigned n = frame.count <= 65535 ? 2 : 4;
    char header[5];
    header[0] =
        static_cast<char>(map ? (n == 2 ? 0xde : 0xdf) : (n == 2 ? 0xdc : 0xdd));
    for (unsigned i = 0; i < n; ++i)
      header[1 + i] = static_cast<char>(frame.count >> (8 * (n - i - 1)));
    if (!this->room(n)) return false;
    this->output_.replace(frame.header, 1, header, 1 + n);
    return true;
  }
  HOSQ_ALWAYS_INLINE auto logical_size() const noexcept -> std::size_t {
    return this->output_.size() + buf_len_;
  }
  HOSQ_COLD_NOINLINE void flush() {
    if (buf_len_ != 0) {
      this->output_.append(buf_.data(), buf_len_);
      buf_len_ = 0;
    }
  }
  HOSQ_COLD_NOINLINE auto fail_flushed(ErrorCode code, std::string_view why)
      -> bool {
    flush();
    return this->fail(code, why);
  }
  HOSQ_ALWAYS_INLINE auto has_room(std::size_t count) -> bool {
    const auto cur = logical_size();
    const auto limit = MaxOutput < this->output_.max_size()
                           ? MaxOutput
                           : this->output_.max_size();
    if (cur > limit || count > limit - cur) [[unlikely]]
      return fail_flushed(ErrorCode::output_too_large, "writer output limit");
    return true;
  }
  HOSQ_COLD_NOINLINE auto put_bytes_slow(const char* data, std::size_t n)
      -> bool {
    if (!has_room(n)) return false;
    flush();
    if (n <= buf_.size()) {
      std::memcpy(buf_.data(), data, n);
      buf_len_ = n;
    } else {
      this->output_.append(data, n);
    }
    return true;
  }
  HOSQ_ALWAYS_INLINE auto put_byte(unsigned value) -> bool {
    if constexpr (MaxOutput != std::numeric_limits<std::size_t>::max()) {
      if (!has_room(1)) [[unlikely]]
        return false;
    }
    if (buf_len_ < buf_.size()) [[likely]] {
      buf_[buf_len_++] = static_cast<char>(value);
      return true;
    }
    const char c = static_cast<char>(value);
    return put_bytes_slow(&c, 1);
  }
  HOSQ_ALWAYS_INLINE auto put_bytes(const char* data, std::size_t n) -> bool {
    if constexpr (MaxOutput != std::numeric_limits<std::size_t>::max()) {
      if (!has_room(n)) [[unlikely]]
        return false;
    }
    if (buf_len_ + n <= buf_.size()) [[likely]] {
      if (n != 0) std::memcpy(buf_.data() + buf_len_, data, n);
      buf_len_ += n;
      return true;
    }
    return put_bytes_slow(data, n);
  }
  static void store_be16(char* dst, std::uint16_t v) noexcept {
    if constexpr (std::endian::native == std::endian::little) {
      v = static_cast<std::uint16_t>((v >> 8) | (v << 8));
    }
    std::memcpy(dst, &v, 2);
  }
  static void store_be32(char* dst, std::uint32_t v) noexcept {
    if constexpr (std::endian::native == std::endian::little) {
      v = ((v & 0x000000ffU) << 24) | ((v & 0x0000ff00U) << 8) |
          ((v & 0x00ff0000U) >> 8) | ((v & 0xff000000U) >> 24);
    }
    std::memcpy(dst, &v, 4);
  }
  static void store_be64(char* dst, std::uint64_t v) noexcept {
    if constexpr (std::endian::native == std::endian::little) {
      v = ((v & 0x00000000000000ffULL) << 56) |
          ((v & 0x000000000000ff00ULL) << 40) |
          ((v & 0x0000000000ff0000ULL) << 24) |
          ((v & 0x00000000ff000000ULL) << 8) |
          ((v & 0x000000ff00000000ULL) >> 8) |
          ((v & 0x0000ff0000000000ULL) >> 24) |
          ((v & 0x00ff000000000000ULL) >> 40) |
          ((v & 0xff00000000000000ULL) >> 56);
    }
    std::memcpy(dst, &v, 8);
  }
  auto write_string_unaliased(std::string_view value) -> bool {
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
      char buf[32];
      buf[0] = static_cast<char>(0xa0 + value.size());
      if (!value.empty()) std::memcpy(buf + 1, value.data(), value.size());
      if (!put_bytes(buf, 1 + value.size())) return false;
      return after_value();
    }
    return sized_marker(0xd9, value.size()) &&
           put_bytes(value.data(), value.size()) && after_value();
  }
  auto write_extension_unaliased(std::int8_t type, std::string_view sv) -> bool {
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
  auto before_value() -> bool {
    if (depth_ == 0 && root_)
      return fail_flushed(ErrorCode::invalid_state,
                          "MessagePack root already written");
    return true;
  }
  auto after_value() -> bool {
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
  auto sized_marker(unsigned base, std::size_t n) -> bool {
    char buf[5];
    std::size_t len = 0;
    if (n <= 255) {
      buf[0] = static_cast<char>(base);
      buf[1] = static_cast<char>(n);
      len = 2;
    } else if (n <= 65535) {
      buf[0] = static_cast<char>(base + 1);
      store_be16(buf + 1, static_cast<std::uint16_t>(n));
      len = 3;
    } else {
      buf[0] = static_cast<char>(base + 2);
      store_be32(buf + 1, static_cast<std::uint32_t>(n));
      len = 5;
    }
    return put_bytes(buf, len);
  }
  std::array<char, 4096> buf_;
  std::size_t buf_len_ = 0;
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
      -> bool {
    return writer.template write_const_key<Name>();
  }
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
}  // namespace hosq::ext
