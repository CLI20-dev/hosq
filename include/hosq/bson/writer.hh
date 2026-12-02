#pragma once

#include <array>
#include <charconv>

#include "hosq/bytes_view.hh"
#include "hosq/detail/semantic_writer.hh"
#include "hosq/detail/temporal.hh"
#include "hosq/string_literal.hh"

namespace hosq::bson {
template <std::size_t MaxDepth = 64, std::size_t MaxOutput = 0x7fffffffULL>
class Writer : public ::hosq::detail::SemanticWriter<Writer<MaxDepth, MaxOutput>,
                                                     MaxOutput> {
  using Base = ::hosq::detail::SemanticWriter<Writer, MaxOutput>;
  struct Frame {
    bool array = false;
    bool key = true;
    bool use_const_name = false;
    std::size_t start = 0;
    std::size_t count = 0;
    std::string_view const_name;
    std::string name;
  };

 public:
  explicit Writer(std::string& output) : Base(output) {}
  auto check_string_size(std::size_t n) -> bool {
    if (n >= 0x7fffffffULL || n > MaxOutput)
      return this->fail(ErrorCode::output_too_large,
                        "BSON string length exceeds int32/output limit");
    if (depth_ == 0)
      return this->fail(ErrorCode::unsupported_type,
                        "BSON root must be a document");
    return true;
  }
  auto write_string(std::string_view value) -> bool {
    if (!this->ready() || !this->valid_string(value)) return false;
    if (depth_ != 0 && !frames_[depth_ - 1].array && frames_[depth_ - 1].key) {
      if (value.find('\0') != std::string_view::npos)
        return this->fail(ErrorCode::invalid_token,
                          "BSON key cannot contain NUL");
      frames_[depth_ - 1].name.assign(value.data(), value.size());
      frames_[depth_ - 1].use_const_name = false;
      frames_[depth_ - 1].key = false;
      return true;
    }
    if (this->aliases_output(value)) [[unlikely]] {
      const std::string copy(value);
      return prefix(2) && this->integer_bytes(copy.size() + 1, 4, true) &&
             this->append(copy) && this->byte(0) && after_value();
    }
    return prefix(2) && this->integer_bytes(value.size() + 1, 4, true) &&
           this->append(value) && this->byte(0) && after_value();
  }
  template <StringLiteral Name>
  auto write_const_key() -> bool {
    constexpr auto view = Name.view();
    if (!this->ready() || !check_string_size(view.size())) return false;
    if constexpr (::hosq::detail::invalid_utf8_offset(view) != view.size()) {
      return this->fail(ErrorCode::invalid_utf8,
                        "writer string must be valid UTF-8");
    }
    if constexpr (view.find('\0') != std::string_view::npos) {
      return this->fail(ErrorCode::invalid_token, "BSON key cannot contain NUL");
    }
    if (depth_ != 0 && !frames_[depth_ - 1].array && frames_[depth_ - 1].key) {
      frames_[depth_ - 1].const_name = view;
      frames_[depth_ - 1].use_const_name = true;
      frames_[depth_ - 1].key = false;
      return true;
    }
    return prefix(2) && this->integer_bytes(view.size() + 1, 4, true) &&
           this->append(view) && this->byte(0) && after_value();
  }
  template <std::integral T>
    requires(!std::same_as<T, bool>)
  auto write_number(T value) -> bool {
    if (!this->ready()) return false;
    if constexpr (sizeof(T) > 8)
      return this->fail(ErrorCode::unsupported_type,
                        "BSON integers wider than 64 bits are unsupported");
    if constexpr (!std::is_signed_v<T>) {
      if (static_cast<std::uint64_t>(value) >
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        return this->fail(ErrorCode::out_of_range,
                          "BSON has no uint64 number representation");
    }
    const auto v = static_cast<std::int64_t>(value);
    const bool wide =
        sizeof(T) > 4 || v > std::numeric_limits<std::int32_t>::max();
    return prefix(wide ? 0x12 : 0x10) &&
           this->integer_bytes(static_cast<std::uint64_t>(v), wide ? 8 : 4,
                               true) &&
           after_value();
  }
  template <std::floating_point T>
  auto write_number(T value) -> bool {
    double converted;
    return this->ready() && this->binary_double(value, converted) && prefix(1) &&
           this->integer_bytes(std::bit_cast<std::uint64_t>(converted), 8,
                               true) &&
           after_value();
  }
  auto write_boolean(bool value) -> bool {
    return this->ready() && prefix(8) && this->byte(value ? 1 : 0) &&
           after_value();
  }
  auto write_null() -> bool {
    return this->ready() && prefix(10) && after_value();
  }
  auto write_semantic(const InstantValue& value) -> bool {
    if (!this->ready()) return false;
    std::int64_t milliseconds = 0;
    if (!::hosq::detail::instant_to_milliseconds(value, milliseconds))
      return this->fail(ErrorCode::out_of_range,
                        "BSON datetime requires exact int64 milliseconds");
    return prefix(0x09) &&
           this->integer_bytes(static_cast<std::uint64_t>(milliseconds), 8,
                               true) &&
           after_value();
  }
  auto write_semantic(const Decimal128Value& value) -> bool {
    return this->ready() && prefix(0x13) &&
           this->append({reinterpret_cast<const char*>(value.bytes.data()),
                         value.bytes.size()}) &&
           after_value();
  }
  auto write_semantic(const ObjectIdValue& value) -> bool {
    return this->ready() && prefix(0x07) &&
           this->append({reinterpret_cast<const char*>(value.bytes.data()),
                         value.bytes.size()}) &&
           after_value();
  }
  auto write_semantic(const BsonTimestampValue& value) -> bool {
    return this->ready() && prefix(0x11) &&
           this->integer_bytes(value.increment, 4, true) &&
           this->integer_bytes(value.seconds, 4, true) && after_value();
  }
  auto write_binary(BytesView value) -> bool { return write_binary(value, 0); }
  auto write_binary(BytesView value, std::uint8_t subtype) -> bool {
    if (!this->ready()) return false;
    if (subtype > 9 && subtype < 128)
      return this->fail(ErrorCode::invalid_type_marker,
                        "reserved BSON binary subtype");
    const std::size_t extra = subtype == 2 ? 4 : 0;
    if (value.size() > 0x7fffffffULL - extra || value.size() > MaxOutput)
      return this->fail(ErrorCode::output_too_large,
                        "BSON binary length exceeds int32/output limit");
    const auto sv = value.as_string_view();
    if (this->aliases_output(sv)) [[unlikely]] {
      const std::string copy(sv);
      return prefix(5) && this->integer_bytes(copy.size() + extra, 4, true) &&
             this->byte(subtype) &&
             (subtype != 2 || this->integer_bytes(copy.size(), 4, true)) &&
             this->append(copy) && after_value();
    }
    return prefix(5) && this->integer_bytes(sv.size() + extra, 4, true) &&
           this->byte(subtype) &&
           (subtype != 2 || this->integer_bytes(sv.size(), 4, true)) &&
           this->append(sv) && after_value();
  }

 private:
  friend Base;
  void write_structure(TokenType type) {
    if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
      if (depth_ >= MaxDepth) {
        this->fail(ErrorCode::depth_limit_exceeded, "BSON writer depth");
        return;
      }
      const bool array = type == TokenType::ArrayBegin;
      if (depth_ == 0) {
        if (root_ || array) {
          this->fail(ErrorCode::unsupported_type,
                     "BSON root must be one document");
          return;
        }
      } else if (!prefix(array ? 4 : 3))
        return;
      const auto start = this->output_.size();
      if (!this->integer_bytes(0, 4, true)) return;
      auto& f = frames_[depth_++];
      f.array = array;
      f.key = true;
      f.use_const_name = false;
      f.start = start;
      f.count = 0;
      f.name.clear();
      return;
    }
    if (type == TokenType::ObjectEnd || type == TokenType::ArrayEnd) {
      const bool array = type == TokenType::ArrayEnd;
      if (depth_ == 0 || frames_[depth_ - 1].array != array ||
          (!array && !frames_[depth_ - 1].key)) {
        this->fail(ErrorCode::invalid_state,
                   "mismatched or incomplete BSON container");
        return;
      }
      if (!this->byte(0)) return;
      const auto start = frames_[depth_ - 1].start;
      const auto length = this->output_.size() - start;
      if (length > 0x7fffffffULL) {
        this->fail(ErrorCode::output_too_large,
                   "BSON document length exceeds int32");
        return;
      }
      const auto len32 = static_cast<std::uint32_t>(length);
      if constexpr (std::endian::native == std::endian::little) {
        std::memcpy(this->output_.data() + start, &len32, 4);
      } else {
        for (unsigned i = 0; i < 4; ++i)
          this->output_[start + i] = static_cast<char>(len32 >> (8 * i));
      }
      --depth_;
      (void)after_value();
      return;
    }
    if (type == TokenType::End) {
      if (!root_ || depth_ != 0) {
        this->fail(ErrorCode::invalid_state, "unfinished BSON document");
        return;
      }
      this->finished_ = true;
      return;
    }
    this->fail(ErrorCode::invalid_token, "unexpected BSON writer token");
  }

 private:
  auto prefix(unsigned marker) -> bool {
    if (depth_ == 0)
      return this->fail(ErrorCode::unsupported_type,
                        "BSON root must be a document");
    auto& f = frames_[depth_ - 1];
    if (!f.array && f.key)
      return this->fail(ErrorCode::type_mismatch,
                        "BSON object key must be a string");
    if (f.array) {
      char digits[24];
      const auto res = std::to_chars(digits, digits + sizeof(digits), f.count);
      const std::string_view key(digits,
                                 static_cast<std::size_t>(res.ptr - digits));
      if (!this->room(key.size() + 2)) return false;
      this->output_.push_back(static_cast<char>(marker));
      this->output_.append(key);
      this->output_.push_back('\0');
      return true;
    }
    const std::string_view key = f.use_const_name ? f.const_name : f.name;
    if (!this->room(key.size() + 2)) return false;
    this->output_.push_back(static_cast<char>(marker));
    this->output_.append(key);
    this->output_.push_back('\0');
    return true;
  }
  auto after_value() -> bool {
    if (depth_ == 0) {
      root_ = true;
      return true;
    }
    auto& f = frames_[depth_ - 1];
    f.key = true;
    f.use_const_name = false;
    f.name.clear();
    ++f.count;
    return true;
  }
  std::array<Frame, MaxDepth> frames_{};
  std::size_t depth_ = 0;
  bool root_ = false;
};
}  // namespace hosq::bson
namespace hosq {
template <std::size_t D, std::size_t O>
struct WriterTraits<bson::Writer<D, O>> {
  static constexpr Format format = Format::bson;
  static constexpr bool is_binary_format = true;
  template <StringLiteral Name>
  static auto write_key(bson::Writer<D, O>& writer) -> bool {
    return writer.template write_const_key<Name>();
  }
};
static_assert(WriterConcept<bson::Writer<>>);
}  // namespace hosq
