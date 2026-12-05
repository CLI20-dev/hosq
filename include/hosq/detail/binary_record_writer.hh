#pragma once

#include "hosq/detail/semantic_record_writer.hh"
#include "hosq/detail/wire_integer.hh"

namespace hosq::detail::binary_record {
// Both encodings can emit a small definite map at a local cursor. A null
// result discards the entire staging suffix; no writer state has changed.
template <class W>
struct Cursor {
  static constexpr bool is_cbor = WriterTraits<W>::format == Format::cbor;
  template <class Row>
  static bool contains_output(const W& w, std::span<const Row> rows) noexcept {
    if (rows.empty()) return false;
    const auto less = std::less<const void*>{};
    return !less(&w.output_, rows.data()) &&
           less(&w.output_, rows.data() + rows.size());
  }

  struct ArrayStart {
    std::size_t output_size;
    std::size_t buffered;
    std::size_t depth;
  };

  static HOSQ_ALWAYS_INLINE auto write_known_header(W& w, std::size_t count)
      -> bool {
    if (count <= (is_cbor ? 23u : 15u)) return false;
    if constexpr (!is_cbor) {
      if (count > 0xffffffffULL ||
          (w.depth_ > 1 && w.frames_[w.depth_ - 2].count == 0xffffffffULL))
        return false;
    }
    char header[9];
    std::size_t size;
    if constexpr (is_cbor) {
      size = W::encode_head(header, 4, count);
    } else if (count <= 0xffffu) {
      header[0] = static_cast<char>(0xdc);
      wire_integer::store_be(header + 1, static_cast<std::uint16_t>(count));
      size = 3;
    } else {
      header[0] = static_cast<char>(0xdd);
      wire_integer::store_be(header + 1, static_cast<std::uint32_t>(count));
      size = 5;
    }
    w.buf_[w.buf_len_ - 1] = header[0];
    (void)w.put_bytes(header + 1, size - 1);
    return true;
  }

  template <std::size_t MaxDepth, class Row>
  static HOSQ_COLD_NOINLINE void replay_failed_array(
      W& w, std::span<const Row> rows, ArrayStart start) {
    // Only default native record encoding reaches this path, so replay
    // does not invoke user-defined encoder steps or location callbacks.
    // A flush can move the old buffered prefix to output. Put that prefix
    // back in staging so error offsets match the original flush boundaries.
    if (w.output_.size() > start.output_size) {
      std::memcpy(w.buf_.data(), w.output_.data() + start.output_size,
                  start.buffered - 1);
      w.output_.resize(start.output_size);
    }
    const auto marker = static_cast<char>(is_cbor ? 0x80 : 0x90);
    w.buf_[start.buffered - 1] = marker;
    w.buf_len_ = start.buffered;
    w.depth_ = start.depth;
    const auto header = start.output_size + start.buffered - 1;
    if constexpr (is_cbor)
      w.frames_[start.depth - 1] = {false, 0, header};
    else
      w.frames_[start.depth - 1] = {false, true, 0, header};
    WriterErrorAccess<W>::discard_speculative_error(w);
    if (write_rows<MaxDepth>(w, rows))
      (void)encode_token(w, TokenType::ArrayEnd);
  }

  template <std::size_t MaxDepth, class Row>
  static void write(W& w, std::span<const Row> rows) {
    if (!encode_token(w, TokenType::ArrayBegin)) return;
    const ArrayStart start{w.output_.size(), w.buf_len_, w.depth_};
    const bool known = write_known_header(w, rows.size());
    if (writer_error(w) || !write_rows<MaxDepth>(w, rows)) {
      if (known) replay_failed_array<MaxDepth>(w, rows, start);
      return;
    }
    if (known) {
      --w.depth_;
      (void)w.after_value();
    } else {
      (void)encode_token(w, TokenType::ArrayEnd);
    }
  }

  template <std::size_t MaxDepth, class Row>
  static HOSQ_ALWAYS_INLINE auto write_rows(W& w, std::span<const Row> rows)
      -> bool {
    for (std::size_t i = 0; i < rows.size(); ++i) {
      auto& parent = w.frames_[w.depth_ - 1];
      auto& count = [&]() -> auto& {
        if constexpr (is_cbor)
          return parent.items;
        else
          return parent.count;
      }();
      if (MaxDepth - w.depth_ >= 2 && (is_cbor || count < 0xffffffffULL) &&
          w.buf_len_ < w.buf_.size()) {
        auto* start = w.buf_.data() + w.buf_len_;
        if (auto* next =
                append_record(start, w.buf_.data() + w.buf_.size(), rows[i])) {
          w.buf_len_ += static_cast<std::size_t>(next - start);
          ++count;
          continue;
        }
      }
      if (!hosq::encode_at(
              w, [&] { return PathSegment::element(i); },
              [&] { return encode_native_value(rows[i], w); }))
        return false;
    }
    return true;
  }

  template <class T>
  static HOSQ_ALWAYS_INLINE auto append_record_value(char* out, const char* end,
                                                     const T& v) -> char* {
    if constexpr (::hosq::detail::IsEncodeOptional<T>::value) {
      return v ? append_record_value(out, end, *v) : nullptr;
    } else if constexpr (std::same_as<T, bool>) {
      *out++ = static_cast<char>((is_cbor ? 0xf4 : 0xc2) + unsigned(v));
    } else if constexpr (std::integral<T> && sizeof(T) <= 8) {
      if constexpr (is_cbor) {
        const auto [major, arg] = W::integer_head(v);
        out += W::encode_head(out, major, arg);
      } else
        out += W::encode_integer(out, v);
    } else if constexpr (std::same_as<T, float>) {
      *out++ = static_cast<char>(is_cbor ? 0xfa : 0xca);
      wire_integer::store_be(out, std::bit_cast<std::uint32_t>(v));
      out += 4;
    } else if constexpr (std::same_as<T, double>) {
      *out++ = static_cast<char>(is_cbor ? 0xfb : 0xcb);
      wire_integer::store_be(out, std::bit_cast<std::uint64_t>(v));
      out += 8;
    } else if constexpr (std::same_as<T, std::string>) {
      if (v.size() > 65535 ||
          v.size() + 3 > static_cast<std::size_t>(end - out))
        return nullptr;
      if constexpr (is_cbor)
        out += W::encode_head(out, 3, v.size());
      else if (v.size() <= 31)
        *out++ = static_cast<char>(0xa0 + v.size());
      else if (v.size() <= 255) {
        *out++ = static_cast<char>(0xd9);
        *out++ = static_cast<char>(v.size());
      } else {
        *out++ = static_cast<char>(0xda);
        wire_integer::store_be(out, static_cast<std::uint16_t>(v.size()));
        out += 2;
      }
      // The two bounded words cover the string completely. Reusing those
      // loads for both validation and emission avoids a second tiny copy.
      if (v.size() >= 8 && v.size() <= 16) {
        std::uint64_t first, last;
        std::memcpy(&first, v.data(), 8);
        std::memcpy(&last, v.data() + v.size() - 8, 8);
        if (((first | last) & 0x8080808080808080ULL) == 0) {
          std::memcpy(out, &first, 8);
          std::memcpy(out + v.size() - 8, &last, 8);
          return out + v.size();
        }
      }
      if (::hosq::detail::invalid_utf8_offset(v) != v.size()) return nullptr;
      std::memcpy(out, v.data(), v.size());
      out += v.size();
    } else if constexpr (requires { typename T::value_type; }) {
      using Item = typename T::value_type;
      if (v.size() > 65535 ||
          v.size() > (static_cast<std::size_t>(end - out) - 3) / 9)
        return nullptr;
      if constexpr (is_cbor)
        out += W::encode_head(out, 4, v.size());
      else if (v.size() <= 15)
        *out++ = static_cast<char>(0x90 + v.size());
      else {
        *out++ = static_cast<char>(0xdc);
        wire_integer::store_be(out, static_cast<std::uint16_t>(v.size()));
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
    using F = record_encode::record_field_t<Field>;
    if constexpr (::hosq::detail::IsOmitAbsentField<F>::value)
      if (!(*f).has_value()) return true;
    constexpr auto key = F::key_literal.view();
    if constexpr (key.size() > (is_cbor ? 23 : 31) ||
                  ::hosq::detail::invalid_utf8_offset(key) != key.size())
      return false;
    if (static_cast<std::size_t>(end - out) < 1 + key.size() + 9) return false;
    *out++ = static_cast<char>((is_cbor ? 0x60 : 0xa0) + key.size());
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
    if constexpr (std::tuple_size_v<decltype(fields)> > (is_cbor ? 23 : 15))
      return nullptr;
    auto* out = start + 1;
    unsigned count = 0;
    if (!std::apply(
            [&](const auto&... f) {
              return (append_record_field(out, end, count, f) && ...);
            },
            fields))
      return nullptr;
    *start = static_cast<char>((is_cbor ? 0xa0 : 0x80) + count);
    return out;
  }
};
}  // namespace hosq::detail::binary_record
