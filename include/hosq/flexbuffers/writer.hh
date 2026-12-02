#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/bytes_view.hh"
#include "hosq/detail/semantic_writer.hh"
#include "hosq/string_literal.hh"

namespace hosq::flexbuffers {
namespace detail {
enum class Type : std::uint8_t {
  Null = 0,
  Int = 1,
  UInt = 2,
  Float = 3,
  Key = 4,
  String = 5,
  IndirectInt = 6,
  IndirectUInt = 7,
  IndirectFloat = 8,
  Map = 9,
  Vector = 10,
  VectorInt = 11,
  VectorUInt = 12,
  VectorFloat = 13,
  VectorKey = 14,
  VectorStringDeprecated = 15,
  Blob = 25,
  Bool = 26,
  VectorBool = 36,
};

enum class BitWidth : std::uint8_t { W8 = 0, W16 = 1, W32 = 2, W64 = 3 };

constexpr auto width_u(std::uint64_t u) noexcept -> BitWidth {
  if (u <= 0xffULL) return BitWidth::W8;
  if (u <= 0xffffULL) return BitWidth::W16;
  if (u <= 0xffffffffULL) return BitWidth::W32;
  return BitWidth::W64;
}

constexpr auto width_i(std::int64_t i) noexcept -> BitWidth {
  if (i >= -128 && i <= 127) return BitWidth::W8;
  if (i >= -32768 && i <= 32767) return BitWidth::W16;
  if (i >= std::numeric_limits<std::int32_t>::min() &&
      i <= std::numeric_limits<std::int32_t>::max())
    return BitWidth::W32;
  return BitWidth::W64;
}

constexpr auto width_f(double d) noexcept -> BitWidth {
  if (static_cast<double>(static_cast<float>(d)) == d) return BitWidth::W32;
  return BitWidth::W64;
}

constexpr auto byte_width(BitWidth bw) noexcept -> std::size_t {
  return std::size_t{1} << static_cast<unsigned>(bw);
}

constexpr auto pack_type(Type t, BitWidth bw) noexcept -> std::uint8_t {
  return static_cast<std::uint8_t>((static_cast<unsigned>(t) << 2) |
                                   static_cast<unsigned>(bw));
}

constexpr auto is_inline(Type t) noexcept -> bool {
  return t <= Type::Float || t == Type::Bool;
}
}  // namespace detail

// FlatBuffers FlexBuffers wire-compatible writer. Writes strings/keys/blobs
// immediately into the buffer and finalizes vectors/maps bottom-up with
// lexicographically sorted map keys and minimum bit-width packing.
template <std::size_t MaxDepth = 64,
          std::size_t MaxOutput = std::numeric_limits<std::size_t>::max()>
class Writer : public ::hosq::detail::SemanticWriter<Writer<MaxDepth, MaxOutput>,
                                                     MaxOutput> {
  using Base = ::hosq::detail::SemanticWriter<Writer, MaxOutput>;
  using FType = detail::Type;
  using BitWidth = detail::BitWidth;

  struct Value {
    std::uint64_t u = 0;
    FType type = FType::Null;
    BitWidth min_bit_width = BitWidth::W8;

    auto elem_width(std::size_t buf_size, std::size_t elem_index) const noexcept
        -> BitWidth {
      if (detail::is_inline(type)) return min_bit_width;
      // Offset is relative to the element's aligned position.
      for (unsigned bw = 0; bw < 4; ++bw) {
        const std::size_t w = std::size_t{1} << bw;
        const std::size_t pad = (~buf_size + 1) & (w - 1);
        const std::size_t elem_pos = buf_size + pad + elem_index * w;
        const std::uint64_t offset = elem_pos - u;
        if (detail::width_u(offset) <= static_cast<BitWidth>(bw))
          return static_cast<BitWidth>(bw);
      }
      return BitWidth::W64;
    }

    auto packed_type(BitWidth parent_bw) const noexcept -> std::uint8_t {
      return detail::pack_type(
          type, detail::is_inline(type) ? parent_bw : min_bit_width);
    }
  };

  struct Frame {
    bool map = false;
    bool key = true;
    std::size_t stack_start = 0;
  };

 public:
  explicit Writer(std::string& output) : Base(output) { stack_.reserve(64); }

  auto check_string_size(std::size_t n) -> bool {
    if (n > MaxOutput)
      return this->fail(ErrorCode::output_too_large,
                        "FlexBuffers string exceeds output limit");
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
  auto write_const_key() -> bool {
    constexpr auto view = Name.view();
    if (!this->ready() || !check_string_size(view.size()) || !before_value())
      return false;
    if constexpr (::hosq::detail::invalid_utf8_offset(view) != view.size()) {
      return this->fail(ErrorCode::invalid_utf8,
                        "writer string must be valid UTF-8");
    }
    return write_string_unaliased(view);
  }

  template <std::integral T>
    requires(!std::same_as<T, bool>)
  auto write_number(T value) -> bool {
    if (!this->ready() || !before_value()) return false;
    if constexpr (sizeof(T) > 8)
      return this->fail(ErrorCode::unsupported_type,
                        "FlexBuffers integers wider than 64 bits unsupported");
    if constexpr (std::is_signed_v<T>) {
      const auto iv = static_cast<std::int64_t>(value);
      push_value(Value{static_cast<std::uint64_t>(iv), FType::Int,
                       detail::width_i(iv)});
    } else {
      const auto uv = static_cast<std::uint64_t>(value);
      push_value(Value{uv, FType::UInt, detail::width_u(uv)});
    }
    return after_value();
  }

  template <std::floating_point T>
  auto write_number(T value) -> bool {
    if (!this->ready() || !before_value()) return false;
    double converted = 0.0;
    if (!this->binary_double(value, converted)) return false;
    push_value(Value{std::bit_cast<std::uint64_t>(converted), FType::Float,
                     detail::width_f(converted)});
    return after_value();
  }

  auto write_boolean(bool value) -> bool {
    if (!this->ready() || !before_value()) return false;
    push_value(Value{value ? 1ULL : 0ULL, FType::Bool, BitWidth::W8});
    return after_value();
  }

  auto write_null() -> bool {
    if (!this->ready() || !before_value()) return false;
    push_value(Value{0ULL, FType::Null, BitWidth::W8});
    return after_value();
  }

  auto write_binary(BytesView value) -> bool {
    if (!this->ready() || !check_string_size(value.size()) || !before_value())
      return false;
    const auto sv = value.as_string_view();
    if (this->aliases_output(sv)) [[unlikely]] {
      const std::string copy(sv);
      return write_blob_unaliased(copy);
    }
    return write_blob_unaliased(sv);
  }

 private:
  friend Base;

  auto align(BitWidth bw) -> bool {
    const std::size_t w = detail::byte_width(bw);
    const std::size_t pad = (~this->output_.size() + 1) & (w - 1);
    if (pad == 0) return true;
    if (!this->room(pad)) return false;
    this->output_.append(pad, '\0');
    return true;
  }

  auto write_le(std::uint64_t v, BitWidth bw) -> bool {
    return this->integer_bytes(v, static_cast<unsigned>(detail::byte_width(bw)),
                               true);
  }

  auto write_any(const Value& val, BitWidth bw) -> bool {
    if (val.type == FType::Float) {
      const double d = std::bit_cast<double>(val.u);
      if (bw == BitWidth::W32) {
        const float f = static_cast<float>(d);
        return write_le(std::bit_cast<std::uint32_t>(f), BitWidth::W32);
      }
      return write_le(val.u, BitWidth::W64);
    }
    if (detail::is_inline(val.type)) {
      return write_le(val.u, bw);
    }
    const std::size_t cur = this->output_.size();
    const std::uint64_t rel = cur - val.u;
    return write_le(rel, bw);
  }

  auto write_string_unaliased(std::string_view sv) -> bool {
    if (depth_ != 0 && frames_[depth_ - 1].map && frames_[depth_ - 1].key) {
      if (sv.find('\0') != std::string_view::npos)
        return this->fail(ErrorCode::invalid_token,
                          "FlexBuffers key cannot contain NUL");
      const std::size_t start = this->output_.size();
      if (!this->room(sv.size() + 1)) return false;
      this->output_.append(sv);
      this->output_.push_back('\0');
      push_value(Value{start, FType::Key, BitWidth::W8});
      return after_value();
    }
    const BitWidth bw = detail::width_u(sv.size());
    if (!align(bw) || !write_le(sv.size(), bw)) return false;
    const std::size_t start = this->output_.size();
    if (!this->room(sv.size() + 1)) return false;
    this->output_.append(sv);
    this->output_.push_back('\0');
    push_value(Value{start, FType::String, bw});
    return after_value();
  }

  auto write_blob_unaliased(std::string_view sv) -> bool {
    const BitWidth bw = detail::width_u(sv.size());
    if (!align(bw) || !write_le(sv.size(), bw)) return false;
    const std::size_t start = this->output_.size();
    if (!this->append(sv)) return false;
    push_value(Value{start, FType::Blob, bw});
    return after_value();
  }

  void push_value(Value v) { stack_.push_back(v); }

  auto before_value() -> bool {
    if (depth_ == 0 && root_)
      return this->fail(ErrorCode::invalid_state,
                        "FlexBuffers root already written");
    if (depth_ != 0 && frames_[depth_ - 1].map && frames_[depth_ - 1].key)
      return true;  // key check handled in write_string / write_structure
    return true;
  }

  auto after_value() -> bool {
    if (depth_ == 0) {
      root_ = true;
      return true;
    }
    auto& f = frames_[depth_ - 1];
    if (f.map) f.key = !f.key;
    return true;
  }

  auto key_view(const Value& key_val) const noexcept -> std::string_view {
    const char* s = this->output_.data() + key_val.u;
    return std::string_view(s);
  }

  auto create_vector(std::size_t start, std::size_t len, std::size_t step,
                     bool typed, bool fixed, const Value* keys, Value& out)
      -> bool {
    BitWidth bw = detail::width_u(len);
    std::size_t prefix_elems = 1;
    if (keys) {
      const BitWidth kbw = keys->elem_width(this->output_.size(), 0);
      if (kbw > bw) bw = kbw;
      prefix_elems += 2;
    }
    for (std::size_t i = 0; i < len; ++i) {
      const BitWidth ebw = stack_[start + i * step].elem_width(
          this->output_.size(), i + prefix_elems);
      if (ebw > bw) bw = ebw;
    }
    if (!align(bw)) return false;
    if (keys) {
      if (!write_any(*keys, bw)) return false;
      if (!write_le(detail::byte_width(keys->min_bit_width), bw)) return false;
    }
    if (!fixed) {
      if (!write_le(len, bw)) return false;
    }
    const std::size_t vloc = this->output_.size();
    for (std::size_t i = 0; i < len; ++i) {
      if (!write_any(stack_[start + i * step], bw)) return false;
    }
    if (!typed) {
      if (!this->room(len)) return false;
      for (std::size_t i = 0; i < len; ++i) {
        this->output_.push_back(
            static_cast<char>(stack_[start + i * step].packed_type(bw)));
      }
    }
    const FType vtype = keys    ? FType::Map
                        : typed ? FType::VectorKey
                                : FType::Vector;
    out = Value{vloc, vtype, bw};
    return true;
  }

  void write_structure(TokenType type) {
    if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
      if (depth_ >= MaxDepth) {
        this->fail(ErrorCode::depth_limit_exceeded, "FlexBuffers writer depth");
        return;
      }
      if (depth_ == 0 && root_) {
        this->fail(ErrorCode::invalid_state, "FlexBuffers root already written");
        return;
      }
      if (depth_ != 0 && frames_[depth_ - 1].map && frames_[depth_ - 1].key) {
        this->fail(ErrorCode::type_mismatch,
                   "FlexBuffers map key must be a string");
        return;
      }
      frames_[depth_++] =
          Frame{type == TokenType::ObjectBegin, true, stack_.size()};
      return;
    }
    if (type == TokenType::ObjectEnd || type == TokenType::ArrayEnd) {
      const bool map = type == TokenType::ObjectEnd;
      if (depth_ == 0 || frames_[depth_ - 1].map != map ||
          (map && !frames_[depth_ - 1].key)) {
        this->fail(ErrorCode::invalid_state,
                   "mismatched or incomplete FlexBuffers container");
        return;
      }
      const auto frame = frames_[--depth_];
      Value result;
      if (map) {
        const std::size_t pair_count = (stack_.size() - frame.stack_start) / 2;
        if (pair_count > 1) {
          // Sort (key, value) pairs lexicographically by key.
          std::vector<std::pair<Value, Value>> pairs;
          pairs.reserve(pair_count);
          for (std::size_t i = 0; i < pair_count; ++i) {
            pairs.emplace_back(stack_[frame.stack_start + i * 2],
                               stack_[frame.stack_start + i * 2 + 1]);
          }
          std::sort(pairs.begin(), pairs.end(),
                    [&](const auto& a, const auto& b) {
                      return key_view(a.first) < key_view(b.first);
                    });
          for (std::size_t i = 0; i < pair_count; ++i) {
            stack_[frame.stack_start + i * 2] = pairs[i].first;
            stack_[frame.stack_start + i * 2 + 1] = pairs[i].second;
          }
        }
        Value keys_vec;
        if (!create_vector(frame.stack_start, pair_count, 2, true, false,
                           nullptr, keys_vec))
          return;
        if (!create_vector(frame.stack_start + 1, pair_count, 2, false, false,
                           &keys_vec, result))
          return;
      } else {
        const std::size_t len = stack_.size() - frame.stack_start;
        if (!create_vector(frame.stack_start, len, 1, false, false, nullptr,
                           result))
          return;
      }
      stack_.resize(frame.stack_start);
      push_value(result);
      (void)after_value();
      return;
    }
    if (type == TokenType::End) {
      if (depth_ != 0 || !root_ || stack_.size() != 1) {
        this->fail(ErrorCode::invalid_state, "unfinished FlexBuffers document");
        return;
      }
      const Value root_val = stack_.back();
      stack_.pop_back();
      const BitWidth bw = root_val.elem_width(this->output_.size(), 0);
      if (!align(bw) || !write_any(root_val, bw) ||
          !this->byte(root_val.packed_type(bw)) ||
          !this->byte(static_cast<unsigned>(detail::byte_width(bw))))
        return;
      this->finished_ = true;
      return;
    }
    this->fail(ErrorCode::invalid_token, "unexpected FlexBuffers writer token");
  }

  std::array<Frame, MaxDepth> frames_{};
  std::size_t depth_ = 0;
  std::vector<Value> stack_;
  bool root_ = false;
};
}  // namespace hosq::flexbuffers

namespace hosq {
template <std::size_t D, std::size_t O>
struct WriterTraits<flexbuffers::Writer<D, O>> {
  static constexpr Format format = Format::flexbuffers;
  static constexpr bool is_binary_format = true;
  template <StringLiteral Name>
  static auto write_key(flexbuffers::Writer<D, O>& writer) -> bool {
    return writer.template write_const_key<Name>();
  }
};
static_assert(WriterConcept<flexbuffers::Writer<>>);
}  // namespace hosq
