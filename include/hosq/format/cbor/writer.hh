#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/bytes_view.hh"
#include "hosq/detail/binary_record_writer.hh"
#include "hosq/detail/buffered_binary_writer.hh"
#include "hosq/detail/semantic_record_writer.hh"
#include "hosq/dom.hh"
#include "hosq/string_literal.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::cbor::detail {

using ::hosq::detail::wire_integer::store_be;

}

namespace hosq::cbor {

// RFC 8949 CBOR writer with shortest-form integers, in-place small-container
// backpatching, and zero-copy string/binary emission.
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
    bool map = false;
    // Keys and values both count as one wire item. Only a map's closing
    // header needs to convert wire items into key/value pairs.
    std::uint64_t items = 0;

    [[nodiscard]] auto count() const noexcept -> std::uint64_t;

    std::size_t header = 0;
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

  HOSQ_ALWAYS_INLINE auto write_boolean(bool value) -> bool;

  auto write_null() -> bool;

  auto write_binary(BytesView value) -> bool;

  auto write_dom(DomView dom) -> bool;

 private:
  using Base::output_;
  friend struct ::hosq::detail::binary_record::Cursor<Writer>;
  friend SemanticBase;

  HOSQ_ALWAYS_INLINE static auto encode_head(char* buf, unsigned major,
                                             std::uint64_t arg) -> std::size_t;

  // Branchless multi-byte integer encoding for 64-bit values into a buffer
  // with >= 9 writable bytes. Narrower types keep the compact branching path.
  template <std::integral T>
  HOSQ_ALWAYS_INLINE static auto encode_int9(char* buf, T value) noexcept
      -> std::size_t;

  template <std::integral T>
  HOSQ_ALWAYS_INLINE static auto integer_head(T value)
      -> std::pair<unsigned, std::uint64_t>;

  template <std::integral T>
  HOSQ_ALWAYS_INLINE auto write_integral_item(T value) -> bool;

  HOSQ_ALWAYS_INLINE auto write_head(unsigned major, std::uint64_t arg) -> bool;

  HOSQ_ALWAYS_INLINE auto before_value() -> bool;

  HOSQ_ALWAYS_INLINE auto after_value() -> bool;

  HOSQ_COLD_NOINLINE auto patch_large_header(Frame frame, unsigned base) -> bool;

  HOSQ_ALWAYS_INLINE void write_structure(TokenType type);

  std::array<Frame, MaxDepth> frames_;
  std::size_t depth_ = 0;
  bool root_ = false;
};

}  // namespace hosq::cbor

namespace hosq {

template <std::size_t D, std::size_t O>
struct WriterTraits<cbor::Writer<D, O>> {
  using native_record_traits = WriterTraits;
  static constexpr Format format = Format::cbor;
  static constexpr bool is_binary_format = true;

  template <StringLiteral Name>
  static HOSQ_ALWAYS_INLINE auto write_key(cbor::Writer<D, O>& writer) -> bool;
};

static_assert(WriterConcept<cbor::Writer<>>);

}  // namespace hosq

namespace hosq::ext {

template <std::size_t D, auto Step>
  requires ::hosq::detail::semantic_record::RecordStep<
      std::remove_cvref_t<decltype(Step)>>
struct EncodePipeline<cbor::Writer<D>, Pipeline<Step>>
    : ::hosq::detail::semantic_record::EncodeStep<cbor::Writer<D>, Step> {
  using default_pipeline = EncodePipeline;
};

template <std::size_t D, std::size_t O>
struct EncodeDom<cbor::Writer<D, O>> {
  auto operator()(DomView dom, cbor::Writer<D, O>& writer) const -> bool;
};

}  // namespace hosq::ext

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::cbor {

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::Frame::count() const noexcept
    -> std::uint64_t {
  return items >> map;
}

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
  if (n > MaxOutput)
    return fail_flushed(ErrorCode::output_too_large,
                        "CBOR string exceeds output limit");
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_string(std::string_view value)
    -> bool {
  if (!this->ready() || !this->valid_string(value) || !before_value())
    return false;
  if (this->aliases_output(value)) [[unlikely]] {
    const std::string copy(value);
    return write_head(3, copy.size()) && put_bytes(copy.data(), copy.size()) &&
           after_value();
  }
  if (value.size() <= 23) [[likely]] {
    const auto size = 1 + value.size();
    const auto head = static_cast<char>((3u << 5) | value.size());
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      if (buf_.size() - buf_len_ >= size) [[likely]] {
        auto* dst = buf_.data() + buf_len_;
        dst[0] = head;
        if (!value.empty()) std::memcpy(dst + 1, value.data(), value.size());
        buf_len_ += size;
        return after_value();
      }
    }
    std::array<char, 24> tmp{};
    tmp[0] = head;
    if (!value.empty()) std::memcpy(tmp.data() + 1, value.data(), value.size());
    return put_bytes(tmp.data(), size) && after_value();
  }
  return write_head(3, value.size()) && put_bytes(value.data(), value.size()) &&
         after_value();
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
  if constexpr (view.size() <= 23) {
    static constexpr auto kEncoded = []() -> auto {
      constexpr auto v = Name.view();
      std::array<char, 1 + v.size()> buf{};
      buf[0] = static_cast<char>((3u << 5) | v.size());
      for (std::size_t i = 0; i < v.size(); ++i) buf[1 + i] = v[i];
      return buf;
    }();
    if (!put_bytes(kEncoded.data(), kEncoded.size())) [[unlikely]]
      return false;
    return after_value();
  }
  return write_head(3, view.size()) && put_bytes(view.data(), view.size()) &&
         after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
  requires(!std::same_as<T, bool>)
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_number(T value)
    -> bool {
  if (!this->ready() || !before_value()) [[unlikely]]
    return false;
  if constexpr (sizeof(T) > 8)
    return fail_flushed(ErrorCode::unsupported_type,
                        "CBOR integers wider than 64 bits are unsupported");
  if constexpr (std::is_signed_v<T>) {
    if (value < 0) {
      // Major type 1 encodes -1 - arg.
      const auto mag = static_cast<std::uint64_t>(-(value + 1));
      return write_head(1, mag) && after_value();
    }
  }
  return write_head(0, static_cast<std::uint64_t>(value)) && after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::floating_point T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_number(T value)
    -> bool {
  if (!this->ready() || !before_value()) [[unlikely]]
    return false;
  if constexpr (std::same_as<T, float>) {
    std::array<char, 5> buf{};
    buf[0] = static_cast<char>(0xfa);
    detail::store_be(buf.data() + 1, std::bit_cast<std::uint32_t>(value));
    return put_bytes(buf.data(), 5) && after_value();
  } else {
    double converted = 0.0;
    if (!this->binary_double(value, converted)) [[unlikely]] {
      flush();
      return false;
    }
    std::array<char, 9> buf{};
    buf[0] = static_cast<char>(0xfb);
    detail::store_be(buf.data() + 1, std::bit_cast<std::uint64_t>(converted));
    return put_bytes(buf.data(), 9) && after_value();
  }
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <class T>
  requires(std::same_as<T, float> || std::same_as<T, double>)
auto Writer<MaxDepth, MaxOutput>::try_write_real_array(std::span<const T> values)
    -> bool {
  // The shortest array header and all IEEE payloads fit in one run.
  // A limit or unusual container falls through before changing state.
  if (depth_ >= MaxDepth || values.size() > 23) return false;
  constexpr auto width = 1 + sizeof(T);
  const auto bytes = 1 + width * values.size();
  const auto limit = std::min(MaxOutput, this->output_.max_size());
  if (bytes > buf_.size() - buf_len_ || logical_size() > limit ||
      bytes > limit - logical_size())
    return false;
  if (!this->ready() || !before_value()) return true;
  auto* dst = buf_.data() + buf_len_;
  *dst++ = static_cast<char>(0x80 + values.size());
  for (T item : values) {
    if constexpr (std::same_as<T, float>) {
      *dst++ = static_cast<char>(0xfa);
      detail::store_be(dst, std::bit_cast<std::uint32_t>(item));
    } else {
      *dst++ = static_cast<char>(0xfb);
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
    return fail_flushed(ErrorCode::depth_limit_exceeded, "CBOR writer depth");
  if (!write_head(4, values.size())) return false;
  if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
    constexpr std::size_t max_size = 1 + sizeof(T);
    while (!values.empty()) {
      // Each item fits in max_size bytes. Write a whole run before updating
      // writer state; the normal single-item path still handles boundaries.
      const auto remaining = (buf_.size() - buf_len_) / max_size;
      if (remaining == 0) {
        if (!write_integral_item(values.front())) return false;
        values = values.subspan(1);
        continue;
      }
      const auto count = std::min(remaining, values.size());
      char* const begin = buf_.data() + buf_len_;
      char* cursor = begin;
      for (T value : values.first(count)) {
        cursor += encode_int9(cursor, value);
      }
      buf_len_ += static_cast<std::size_t>(cursor - begin);
      values = values.subspan(count);
    }
  } else {
    for (T value : values) {
      if (!write_integral_item(value)) return false;
    }
  }
  return after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_boolean(bool value)
    -> bool {
  return this->ready() && before_value() && put_byte(value ? 0xf5 : 0xf4) &&
         after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_null() -> bool {
  return this->ready() && before_value() && put_byte(0xf6) && after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
inline auto Writer<MaxDepth, MaxOutput>::write_binary(BytesView value) -> bool {
  if (!this->ready() || !check_string_size(value.size()) || !before_value())
    return false;
  const auto sv = value.as_string_view();
  if (this->aliases_output(sv)) [[unlikely]] {
    const std::string copy(sv);
    return write_head(2, copy.size()) && put_bytes(copy.data(), copy.size()) &&
           after_value();
  }
  return write_head(2, sv.size()) && put_bytes(sv.data(), sv.size()) &&
         after_value();
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::encode_head(
    char* buf, unsigned major, std::uint64_t arg) -> std::size_t {
  const unsigned base = major << 5;
  std::size_t len = 0;
  if (arg <= 23) {
    buf[0] = static_cast<char>(base | static_cast<unsigned>(arg));
    len = 1;
  } else if (arg <= 0xffULL) {
    buf[0] = static_cast<char>(base | 24u);
    buf[1] = static_cast<char>(arg);
    len = 2;
  } else if (arg <= 0xffffULL) {
    buf[0] = static_cast<char>(base | 25u);
    detail::store_be(buf + 1, static_cast<std::uint16_t>(arg));
    len = 3;
  } else if (arg <= 0xffffffffULL) {
    buf[0] = static_cast<char>(base | 26u);
    detail::store_be(buf + 1, static_cast<std::uint32_t>(arg));
    len = 5;
  } else {
    buf[0] = static_cast<char>(base | 27u);
    detail::store_be<std::uint64_t>(buf + 1, arg);
    len = 9;
  }
  return len;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::encode_int9(
    char* buf, T value) noexcept -> std::size_t {
  const auto [major, arg] = integer_head(value);
  if constexpr (sizeof(T) == 8 && std::endian::native == std::endian::little) {
    const unsigned base = major << 5;
    if (arg <= 23ULL) {
      buf[0] = static_cast<char>(base | static_cast<unsigned>(arg));
      return 1u;
    }
    const unsigned k = static_cast<unsigned>(arg > 0xffULL) +
                       static_cast<unsigned>(arg > 0xffffULL) +
                       static_cast<unsigned>(arg > 0xffffffffULL);
    const unsigned n = 1u << k;
    buf[0] = static_cast<char>(base | (24u + k));
    const std::uint64_t payload =
        ::hosq::detail::wire_integer::reverse(arg) >> (64u - 8u * n);
    std::memcpy(buf + 1, &payload, 8);
    return 1u + n;
  } else {
    return encode_head(buf, major, arg);
  }
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::integer_head(T value)
    -> std::pair<unsigned, std::uint64_t> {
  if constexpr (std::is_signed_v<T>) {
    if (value < 0) return {1, static_cast<std::uint64_t>(-(value + 1))};
  }
  return {0, static_cast<std::uint64_t>(value)};
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
template <std::integral T>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_integral_item(T value)
    -> bool {
  auto [major, arg] = integer_head(value);
  return write_head(major, arg);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::write_head(
    unsigned major, std::uint64_t arg) -> bool {
  if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
    if (buf_.size() - buf_len_ >= 9) [[likely]] {
      buf_len_ += encode_head(buf_.data() + buf_len_, major, arg);
      return true;
    }
  }
  std::array<char, 9> tmp{};
  const auto size = encode_head(tmp.data(), major, arg);
  return put_bytes(tmp.data(), size);
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::before_value() -> bool {
  if (depth_ == 0 && root_) [[unlikely]]
    return fail_flushed(ErrorCode::invalid_state, "CBOR root already written");
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE auto Writer<MaxDepth, MaxOutput>::after_value() -> bool {
  if (depth_ == 0) {
    flush();
    root_ = true;
    return true;
  }
  auto& f = frames_[depth_ - 1];
  ++f.items;
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_COLD_NOINLINE inline auto Writer<MaxDepth, MaxOutput>::patch_large_header(
    Frame frame, unsigned base) -> bool {
  flush();
  std::array<char, 9> hdr{};
  unsigned n = 0;
  if (frame.count() <= 0xffULL) {
    hdr[0] = static_cast<char>(base | 24u);
    hdr[1] = static_cast<char>(frame.count());
    n = 1;
  } else if (frame.count() <= 0xffffULL) {
    hdr[0] = static_cast<char>(base | 25u);
    detail::store_be(hdr.data() + 1, static_cast<std::uint16_t>(frame.count()));
    n = 2;
  } else if (frame.count() <= 0xffffffffULL) {
    hdr[0] = static_cast<char>(base | 26u);
    detail::store_be(hdr.data() + 1, static_cast<std::uint32_t>(frame.count()));
    n = 4;
  } else {
    hdr[0] = static_cast<char>(base | 27u);
    detail::store_be<std::uint64_t>(hdr.data() + 1, frame.count());
    n = 8;
  }
  if (!this->room(n)) return false;
  this->output_.replace(frame.header, 1, hdr.data(), 1 + n);
  return true;
}

template <std::size_t MaxDepth, std::size_t MaxOutput>
HOSQ_ALWAYS_INLINE void Writer<MaxDepth, MaxOutput>::write_structure(
    TokenType type) {
  if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
    if (depth_ >= MaxDepth) [[unlikely]] {
      (void)fail_flushed(ErrorCode::depth_limit_exceeded, "CBOR writer depth");
      return;
    }
    if (!before_value()) [[unlikely]]
      return;
    const bool map = type == TokenType::ObjectBegin;
    const auto start = logical_size();
    if (!put_byte((map ? 5u : 4u) << 5)) [[unlikely]]
      return;
    frames_[depth_++] = Frame{map, 0, start};
    return;
  }
  if (type == TokenType::ObjectEnd || type == TokenType::ArrayEnd) {
    const bool map = type == TokenType::ObjectEnd;
    if (depth_ == 0 || frames_[depth_ - 1].map != map ||
        (map && (frames_[depth_ - 1].items & 1))) [[unlikely]] {
      (void)fail_flushed(ErrorCode::invalid_state,
                         "mismatched or incomplete CBOR container");
      return;
    }
    const auto frame = frames_[--depth_];
    const unsigned base = (map ? 5u : 4u) << 5;
    if (frame.count() <= 23) [[likely]] {
      const char marker =
          static_cast<char>(base | static_cast<unsigned>(frame.count()));
      if (frame.header >= this->output_.size()) [[likely]] {
        buf_[frame.header - this->output_.size()] = marker;
      } else {
        this->output_[frame.header] = marker;
      }
    } else {
      if (!patch_large_header(frame, base)) return;
    }
    (void)after_value();
    return;
  }
  if (type == TokenType::End) {
    if (depth_ != 0 || !root_) [[unlikely]] {
      (void)fail_flushed(ErrorCode::invalid_state, "unfinished CBOR document");
      return;
    }
    flush();
    this->finished_ = true;
    return;
  }
  (void)fail_flushed(ErrorCode::invalid_token, "unexpected CBOR writer token");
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

  struct DomBuf {
    std::string& out;
    char* cur;
    char* end;

    void grow(std::size_t need) {
      const auto used = static_cast<std::size_t>(cur - out.data());
      std::size_t next = out.size() * 2;
      if (next < used + need) next = used + need + 256;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
      out.resize_and_overwrite(
          next, [](char*, std::size_t n) noexcept -> std::size_t { return n; });
#else
      out.resize(next);
#endif
      cur = out.data() + used;
      end = out.data() + out.size();
    }

    void ensure(std::size_t n) {
      if (static_cast<std::size_t>(end - cur) < n) [[unlikely]]
        grow(n);
    }

    void put_head(unsigned major, std::uint64_t arg) {
      ensure(9);
      cur += Writer::encode_head(cur, major, arg);
    }

    void put_bytes_str(unsigned major, const char* data, std::size_t len) {
      ensure(9 + len);
      cur += Writer::encode_head(cur, major, len);
      if (len != 0) {
        std::memcpy(cur, data, len);
        cur += len;
      }
    }
  };

  const std::size_t initial =
      std::max(start + arena.size() + nodes.size() * 4 + 64, output_.capacity());
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  output_.resize_and_overwrite(
      initial, [](char*, std::size_t n) noexcept -> std::size_t { return n; });
#else
  output_.resize(initial);
#endif
  DomBuf buf{output_, output_.data() + start, output_.data() + output_.size()};

  auto emit = [&](auto&& self, std::size_t idx, std::size_t cur_depth) -> bool {
    const auto& n = nodes[idx];
    switch (n.kind) {
      case DomKind::Null:
        buf.ensure(1);
        *buf.cur++ = static_cast<char>(0xf6);
        return true;
      case DomKind::Bool:
        buf.ensure(1);
        *buf.cur++ = static_cast<char>(n.aux != 0 ? 0xf5 : 0xf4);
        return true;
      case DomKind::Int64:
        buf.ensure(9);
        buf.cur += encode_int9(buf.cur, std::bit_cast<std::int64_t>(n.payload));
        return true;
      case DomKind::Uint64:
        buf.ensure(9);
        buf.cur += encode_int9(buf.cur, n.payload);
        return true;
      case DomKind::Double:
        buf.ensure(9);
        *buf.cur++ = static_cast<char>(0xfb);
        detail::store_be<std::uint64_t>(buf.cur, n.payload);
        buf.cur += 8;
        return true;
      case DomKind::String: {
        const auto s = ::hosq::detail::dom_string_at(arena, n);
        buf.put_bytes_str(3, s.data(), s.size());
        return true;
      }
      case DomKind::Binary:
        buf.put_bytes_str(2, arena.data() + n.payload, n.count);
        return true;
      case DomKind::Array: {
        if (cur_depth >= MaxDepth) [[unlikely]]
          return false;
        buf.put_head(4, n.count);
        for (std::uint32_t pos = ::hosq::detail::dom_first_child(n);
             pos != ::hosq::detail::kDomNullIdx; pos = nodes[pos].next_sibling) {
          if (!self(self, pos, cur_depth + 1)) return false;
        }
        return true;
      }
      case DomKind::Object: {
        if (cur_depth >= MaxDepth) [[unlikely]]
          return false;
        buf.put_head(5, n.count);
        for (std::uint32_t k = ::hosq::detail::dom_first_child(n);
             k != ::hosq::detail::kDomNullIdx;) {
          const std::uint32_t v = nodes[k].next_sibling;
          if (nodes[k].kind == DomKind::String) [[likely]] {
            const auto key = ::hosq::detail::dom_string_at(arena, nodes[k]);
            buf.put_bytes_str(3, key.data(), key.size());
          } else if (!self(self, k, cur_depth + 1)) {
            return false;
          }
          if (!self(self, v, cur_depth + 1)) return false;
          k = nodes[v].next_sibling;
        }
        return true;
      }
      default:
        return false;
    }
  };

  if (!emit(emit, ::hosq::detail::DomInternalAccess::root(dom), depth_)) {
    output_.resize(start);
    return ::hosq::detail::encode_dom_node(dom, *this);
  }
  output_.resize(static_cast<std::size_t>(buf.cur - output_.data()));
  return after_value();
}

}  // namespace hosq::cbor

namespace hosq {

template <std::size_t D, std::size_t O>
template <StringLiteral Name>
HOSQ_ALWAYS_INLINE auto WriterTraits<cbor::Writer<D, O>>::write_key(
    cbor::Writer<D, O>& writer) -> bool {
  return writer.template write_const_key<Name>();
}

namespace ext {

template <std::size_t D, std::size_t O>
auto EncodeDom<cbor::Writer<D, O>>::operator()(DomView dom,
                                               cbor::Writer<D, O>& writer) const
    -> bool {
  return writer.write_dom(dom);
}

}  // namespace ext

}  // namespace hosq
