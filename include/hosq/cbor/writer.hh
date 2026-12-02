#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "hosq/bytes_view.hh"
#include "hosq/detail/semantic_writer.hh"
#include "hosq/string_literal.hh"

namespace hosq::cbor {
// RFC 8949 CBOR writer with shortest-form integers, in-place small-container
// backpatching, and zero-copy string/binary emission.
template <std::size_t MaxDepth = 64,
          std::size_t MaxOutput = std::numeric_limits<std::size_t>::max()>
class Writer : public ::hosq::detail::SemanticWriter<Writer<MaxDepth, MaxOutput>,
                                                     MaxOutput> {
  using Base = ::hosq::detail::SemanticWriter<Writer, MaxOutput>;
  struct Frame {
    bool map = false;
    bool key = true;
    std::uint64_t count = 0;
    std::size_t header = 0;
  };

 public:
  explicit Writer(std::string& output) : Base(output) {}

  auto check_string_size(std::size_t n) -> bool {
    if (n > MaxOutput)
      return this->fail(ErrorCode::output_too_large,
                        "CBOR string exceeds output limit");
    return true;
  }

  auto write_string(std::string_view value) -> bool {
    if (!this->ready() || !this->valid_string(value) || !before_value())
      return false;
    if (this->aliases_output(value)) [[unlikely]] {
      const std::string copy(value);
      return write_head(3, copy.size()) && this->append(copy) && after_value();
    }
    return write_head(3, value.size()) && this->append(value) && after_value();
  }

  template <StringLiteral Name>
  auto write_const_key() -> bool {
    constexpr auto view = Name.view();
    if (!this->ready() || !check_string_size(view.size()) || !before_value())
      return false;
    if constexpr (::hosq::detail::invalid_utf8_offset(view) != view.size()) {
      return this->fail(ErrorCode::invalid_utf8,
                        "writer string must be valid UTF-8");
    }
    if constexpr (view.size() <= 23) {
      if (!this->room(1 + view.size())) return false;
      this->output_.push_back(static_cast<char>((3u << 5) | view.size()));
      this->output_.append(view);
      return after_value();
    }
    return write_head(3, view.size()) && this->append(view) && after_value();
  }

  template <std::integral T>
    requires(!std::same_as<T, bool>)
  auto write_number(T value) -> bool {
    if (!this->ready() || !before_value()) return false;
    if constexpr (sizeof(T) > 8)
      return this->fail(ErrorCode::unsupported_type,
                        "CBOR integers wider than 64 bits are unsupported");
    if constexpr (std::is_signed_v<T>) {
      if (value < 0) {
        // Major type 1 encodes -1 - arg.
        const std::uint64_t mag = static_cast<std::uint64_t>(-(value + 1));
        return write_head(1, mag) && after_value();
      }
    }
    return write_head(0, static_cast<std::uint64_t>(value)) && after_value();
  }

  template <std::floating_point T>
  auto write_number(T value) -> bool {
    if (!this->ready() || !before_value()) return false;
    if constexpr (std::same_as<T, float>) {
      return this->byte(0xfa) &&
             this->integer_bytes(std::bit_cast<std::uint32_t>(value), 4) &&
             after_value();
    } else {
      double converted = 0.0;
      if (!this->binary_double(value, converted)) return false;
      return this->byte(0xfb) &&
             this->integer_bytes(std::bit_cast<std::uint64_t>(converted), 8) &&
             after_value();
    }
  }

  auto write_boolean(bool value) -> bool {
    return this->ready() && before_value() && this->byte(value ? 0xf5 : 0xf4) &&
           after_value();
  }

  auto write_null() -> bool {
    return this->ready() && before_value() && this->byte(0xf6) && after_value();
  }

  auto write_binary(BytesView value) -> bool {
    if (!this->ready() || !check_string_size(value.size()) || !before_value())
      return false;
    const auto sv = value.as_string_view();
    if (this->aliases_output(sv)) [[unlikely]] {
      const std::string copy(sv);
      return write_head(2, copy.size()) && this->append(copy) && after_value();
    }
    return write_head(2, sv.size()) && this->append(sv) && after_value();
  }

 private:
  friend Base;

  auto write_head(unsigned major, std::uint64_t arg) -> bool {
    const unsigned base = major << 5;
    if (arg <= 23) return this->byte(base | static_cast<unsigned>(arg));
    if (arg <= 0xffULL)
      return this->byte(base | 24u) && this->byte(static_cast<unsigned>(arg));
    if (arg <= 0xffffULL)
      return this->byte(base | 25u) && this->integer_bytes(arg, 2);
    if (arg <= 0xffffffffULL)
      return this->byte(base | 26u) && this->integer_bytes(arg, 4);
    return this->byte(base | 27u) && this->integer_bytes(arg, 8);
  }

  auto before_value() -> bool {
    if (depth_ == 0 && root_)
      return this->fail(ErrorCode::invalid_state, "CBOR root already written");
    return true;
  }

  auto after_value() -> bool {
    if (depth_ == 0) {
      root_ = true;
      return true;
    }
    auto& f = frames_[depth_ - 1];
    if (f.map) {
      f.key = !f.key;
      if (!f.key) return true;
    }
    ++f.count;
    return true;
  }

  void write_structure(TokenType type) {
    if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
      if (depth_ >= MaxDepth) {
        this->fail(ErrorCode::depth_limit_exceeded, "CBOR writer depth");
        return;
      }
      if (!before_value()) return;
      const bool map = type == TokenType::ObjectBegin;
      const auto start = this->output_.size();
      if (!this->byte((map ? 5u : 4u) << 5)) return;
      frames_[depth_++] = Frame{map, true, 0, start};
      return;
    }
    if (type == TokenType::ObjectEnd || type == TokenType::ArrayEnd) {
      const bool map = type == TokenType::ObjectEnd;
      if (depth_ == 0 || frames_[depth_ - 1].map != map ||
          (map && !frames_[depth_ - 1].key)) {
        this->fail(ErrorCode::invalid_state,
                   "mismatched or incomplete CBOR container");
        return;
      }
      const auto frame = frames_[--depth_];
      const unsigned base = (map ? 5u : 4u) << 5;
      if (frame.count <= 23) {
        this->output_[frame.header] =
            static_cast<char>(base | static_cast<unsigned>(frame.count));
      } else {
        char hdr[9];
        unsigned n = 0;
        if (frame.count <= 0xffULL) {
          hdr[0] = static_cast<char>(base | 24u);
          hdr[1] = static_cast<char>(frame.count);
          n = 1;
        } else if (frame.count <= 0xffffULL) {
          hdr[0] = static_cast<char>(base | 25u);
          n = 2;
        } else if (frame.count <= 0xffffffffULL) {
          hdr[0] = static_cast<char>(base | 26u);
          n = 4;
        } else {
          hdr[0] = static_cast<char>(base | 27u);
          n = 8;
        }
        if (n > 1) {
          for (unsigned i = 0; i < n; ++i)
            hdr[1 + i] = static_cast<char>(frame.count >> (8 * (n - i - 1)));
        }
        if (!this->room(n)) return;
        this->output_.replace(frame.header, 1, hdr, 1 + n);
      }
      (void)after_value();
      return;
    }
    if (type == TokenType::End) {
      if (depth_ != 0 || !root_) {
        this->fail(ErrorCode::invalid_state, "unfinished CBOR document");
        return;
      }
      this->finished_ = true;
      return;
    }
    this->fail(ErrorCode::invalid_token, "unexpected CBOR writer token");
  }

  std::array<Frame, MaxDepth> frames_{};
  std::size_t depth_ = 0;
  bool root_ = false;
};
}  // namespace hosq::cbor

namespace hosq {
template <std::size_t D, std::size_t O>
struct WriterTraits<cbor::Writer<D, O>> {
  static constexpr Format format = Format::cbor;
  static constexpr bool is_binary_format = true;
  template <StringLiteral Name>
  static auto write_key(cbor::Writer<D, O>& writer) -> bool {
    return writer.template write_const_key<Name>();
  }
};
static_assert(WriterConcept<cbor::Writer<>>);
}  // namespace hosq
