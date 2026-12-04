#pragma once

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <vector>

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include "hosq/bytes_view.hh"
#include "hosq/detail/semantic_writer.hh"
#include "hosq/detail/temporal.hh"
#include "hosq/string_literal.hh"

namespace hosq::toml {
// Canonical TOML 1.0: one assignment per root member; nested tables and arrays
// of tables use their equivalent inline forms. Keys are always quoted.
template <std::size_t MaxDepth = 64,
          std::size_t MaxOutput = std::numeric_limits<std::size_t>::max()>
class Writer
    : public detail::SemanticWriter<Writer<MaxDepth, MaxOutput>, MaxOutput> {
  using Base = detail::SemanticWriter<Writer, MaxOutput>;
  struct Frame {
    bool array = false;
    bool root = false;
    bool key = true;
    std::size_t count = 0;
    std::array<std::string_view, 16> const_keys{};
    std::array<std::uint64_t, 16> compact_keys{};
    std::size_t const_key_count = 0;
    std::vector<std::string> small_keys;
    std::unordered_set<std::string> keys;
    void reset(bool is_array, bool is_root) noexcept {
      array = is_array;
      root = is_root;
      key = true;
      count = 0;
      const_key_count = 0;
      if (!small_keys.empty()) small_keys.clear();
      if (!keys.empty()) keys.clear();
    }
    template <StringLiteral Name>
    auto insert_const_key() -> bool {
      constexpr auto k = Name.view();
      constexpr auto code = []() -> std::uint64_t {
        constexpr auto text = Name.view();
        if (text.size() > 7) return std::uint64_t{0};
        auto packed = static_cast<std::uint64_t>(text.size() + 1) << 56;
        for (std::size_t i = 0; i < text.size(); ++i)
          packed |= std::uint64_t{static_cast<unsigned char>(text[i])}
                    << (8 * i);
        return packed;
      }();
      if (keys.empty() && small_keys.empty()) [[likely]] {
        if constexpr (code != 0) {
          // With the size in the high byte this is an exact identity for
          // a key of up to seven bytes, not a hash or a sorted-key assumption.
          for (std::size_t i = 0; i < const_key_count; ++i)
            if (compact_keys[i] == code) return false;
        } else {
          for (std::size_t i = 0; i < const_key_count; ++i)
            if (const_keys[i] == k) return false;
        }
        if (const_key_count < const_keys.size()) [[likely]] {
          compact_keys[const_key_count] = code;
          const_keys[const_key_count++] = k;
          return true;
        }
        keys.reserve(32);
        for (std::size_t i = 0; i < const_key_count; ++i)
          keys.emplace(const_keys[i]);
        const_key_count = 0;
      }
      return insert_key(k);
    }
    auto insert_key(std::string_view k) -> bool {
      if (keys.empty()) {
        for (std::size_t i = 0; i < const_key_count; ++i)
          if (const_keys[i] == k) return false;
        for (const auto& existing : small_keys)
          if (existing == k) return false;
        if (const_key_count + small_keys.size() < 16) {
          small_keys.emplace_back(k);
          return true;
        }
        keys.reserve(32);
        for (std::size_t i = 0; i < const_key_count; ++i)
          keys.emplace(const_keys[i]);
        const_key_count = 0;
        for (auto& existing : small_keys) keys.emplace(std::move(existing));
        small_keys.clear();
      }
      return keys.emplace(k).second;
    }
  };

 public:
  explicit Writer(std::string& output) : Base(output) {}
  auto check_string_size(std::size_t n) -> bool {
    if (n > MaxOutput)
      return this->fail(ErrorCode::output_too_large,
                        "TOML string exceeds output limit");
    return true;
  }
  auto write_string(std::string_view value) -> bool {
    if (!this->ready()) return false;
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      if (value.size() <= kShortPlainBytes && depth_ != 0 &&
          (frames_[depth_ - 1].array || !frames_[depth_ - 1].key) &&
          short_plain_ascii(value)) [[likely]] {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
        auto& frame = frames_[depth_ - 1];
        const bool comma = frame.array && frame.count != 0;
        const auto old_size = this->output_.size();
        const auto suffix =
            value.size() + 2 + (comma ? 2U : 0U) + (frame.root ? 1U : 0U);
        if (suffix <= this->output_.capacity() - old_size &&
            !this->aliases_output(value)) {
          this->output_.resize_and_overwrite(
              old_size + suffix,
              [&](char* data, std::size_t) noexcept -> std::size_t {
                auto* p = data + old_size;
                if (comma) {
                  *p++ = ',';
                  *p++ = ' ';
                }
                *p++ = '"';
                if (!value.empty()) {
                  std::memcpy(p, value.data(), value.size());
                  p += value.size();
                }
                *p++ = '"';
                if (frame.root) *p++ = '\n';
                return static_cast<std::size_t>(p - data);
              });
          frame.key = true;
          ++frame.count;
          return true;
        }
#endif
        // Copy into the final spelling before punctuation can reallocate an
        // output string overlapped by value. Prove ASCII and no escaping in
        // one scan, then append the complete string in one operation.
        // Every byte in the appended range is filled below.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
        std::array<char, kShortPlainBytes + 2> quoted;
        quoted[0] = '"';
        if (!value.empty())
          std::memcpy(quoted.data() + 1, value.data(), value.size());
        quoted[value.size() + 1] = '"';
        return before_value() &&
               this->append({quoted.data(), value.size() + 2}) && after_value();
      }
    }
    if (!this->valid_string(value)) return false;
    if (this->aliases_output(value)) [[unlikely]] {
      const std::string copy(value);
      return write_string_unaliased(copy);
    }
    return write_string_unaliased(value);
  }
  template <StringLiteral Name>
  HOSQ_ALWAYS_INLINE auto write_const_key() -> bool {
    constexpr auto view = Name.view();
    if (!this->ready() || !check_string_size(view.size())) [[unlikely]]
      return false;
    if constexpr (::hosq::detail::invalid_utf8_offset(view) != view.size()) {
      return this->fail(ErrorCode::invalid_utf8,
                        "writer string must be valid UTF-8");
    }
    if (depth_ != 0 && !frames_[depth_ - 1].array && frames_[depth_ - 1].key)
        [[likely]] {
      auto& f = frames_[depth_ - 1];
      if (!f.template insert_const_key<Name>()) [[unlikely]]
        return this->fail(ErrorCode::duplicate_member,
                          "duplicate TOML output key");
      constexpr bool plain = []() {
        constexpr auto v = Name.view();
        for (unsigned char c : v)
          if (c < 0x20 || c == '"' || c == '\\' || c == 0x7f) return false;
        return true;
      }();
      if constexpr (plain) {
        static constexpr auto kQuotedEq = []() {
          constexpr auto v = Name.view();
          std::array<char, v.size() + 7> buf{};
          buf[0] = ',';
          buf[1] = ' ';
          buf[2] = '"';
          for (std::size_t i = 0; i < v.size(); ++i) buf[3 + i] = v[i];
          buf[3 + v.size()] = '"';
          buf[4 + v.size()] = ' ';
          buf[5 + v.size()] = '=';
          buf[6 + v.size()] = ' ';
          return buf;
        }();
        if (!f.root && f.count) {
          if (!append_literal_fragment<0>(kQuotedEq)) return false;
        } else if (!append_literal_fragment<2>(kQuotedEq)) {
          return false;
        }
      } else {
        if (!f.root && f.count && !this->append(", ")) return false;
        if (!this->append_quoted_string(view) || !this->append(" = "))
          return false;
      }
      f.key = false;
      return true;
    }
    return write_string_unaliased(view);
  }
  template <std::integral T>
    requires(!std::same_as<T, bool>)
  HOSQ_ALWAYS_INLINE auto write_number(T value) -> bool {
    if (!this->ready()) [[unlikely]]
      return false;
    if constexpr (sizeof(T) > 8)
      return this->fail(ErrorCode::unsupported_type,
                        "TOML integers wider than 64 bits are unsupported");
    if constexpr (!std::is_signed_v<T>) {
      if (static_cast<std::uint64_t>(value) >
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        return this->fail(ErrorCode::out_of_range,
                          "TOML integers must fit int64");
    }
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      if (depth_ != 0 && frames_[depth_ - 1].array &&
          this->output_.max_size() - this->output_.size() >= 32) {
        auto& f = frames_[depth_ - 1];
        char line[32];
        char* begin = line;
        if (f.count != 0) {
          *begin++ = ',';
          *begin++ = ' ';
        }
        const auto end = std::to_chars(begin, line + sizeof(line),
                                       static_cast<std::int64_t>(value))
                             .ptr;
        this->output_.append(line, static_cast<std::size_t>(end - line));
        ++f.count;
        return true;
      }
    }
    char data[32];
    const auto result = std::to_chars(data, data + sizeof(data),
                                      static_cast<std::int64_t>(value));
    return before_value() &&
           this->append({data, static_cast<std::size_t>(result.ptr - data)}) &&
           after_value();
  }
  template <std::signed_integral T>
    requires(sizeof(T) <= sizeof(std::int64_t) &&
             MaxOutput == std::numeric_limits<std::size_t>::max())
  HOSQ_ALWAYS_INLINE auto write_number_array(std::span<const T> values) -> bool {
    // Leave low headroom and invalid writer states on the regular path, whose
    // incremental bytes and element error paths are observable.
    constexpr std::size_t kElementBytes = std::numeric_limits<T>::digits10 + 4;
    constexpr std::size_t kFramingBytes = 8;
    const auto room = this->output_.max_size() - this->output_.size();
    if (depth_ == 0 || depth_ >= MaxDepth || room < kFramingBytes ||
        values.size() > (room - kFramingBytes) / kElementBytes) [[unlikely]] {
      if (!hosq::detail::encode_token(*this, TokenType::ArrayBegin))
        return false;
      for (std::size_t i = 0; i < values.size(); ++i)
        if (!hosq::encode_at(
                *this, [&] { return PathSegment::element(i); },
                [&] { return write_number(values[i]); }))
          return false;
      return hosq::detail::encode_token(*this, TokenType::ArrayEnd);
    }

    if (!this->ready() || !before_value()) [[unlikely]]
      return false;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    const auto old_size = this->output_.size();
    const auto spare = this->output_.capacity() - old_size;
    const auto bound = values.size() * kElementBytes + 2;
    if (bound <= spare) {
      // The output buffer is already large enough. Fill one suffix and
      // commit its actual length: there is no staging memcpy or extra
      // reservation, and no per-item string size update.
      this->output_.resize_and_overwrite(
          old_size + bound,
          [old_size, values](char* data,
                             std::size_t capacity) noexcept -> std::size_t {
            char* p = data + old_size;
            char* const end = data + capacity;
            *p++ = '[';
            if (!values.empty()) {
              p = write_integer_digits(p, end, values.front());
              for (const T value : values.subspan(1)) {
                *p++ = ',';
                *p++ = ' ';
                p = write_integer_digits(p, end, value);
              }
            }
            *p++ = ']';
            return static_cast<std::size_t>(p - data);
          });
      return after_value();
    }
#endif
    char buf[768];
    char* p = buf;
    *p++ = '[';
    bool first = true;
    for (T value : values) {
      if (p > buf + sizeof(buf) - kElementBytes - 1) {
        this->output_.append(buf, static_cast<std::size_t>(p - buf));
        p = buf;
      }
      if (!first) {
        *p++ = ',';
        *p++ = ' ';
      }
      first = false;
      p = write_integer_digits(p, buf + sizeof(buf), value);
    }
    *p++ = ']';
    this->output_.append(buf, static_cast<std::size_t>(p - buf));
    return after_value();
  }
  template <std::floating_point T>
  HOSQ_ALWAYS_INLINE auto write_number(T value) -> bool {
    if (!this->ready()) [[unlikely]]
      return false;
    double converted;
    if (!this->binary_double(value, converted)) return false;
    // Both formatters fill the exact prefix that we append.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    std::array<char, 128> data;
    if (auto* end = write_short_eighths(data.data(), converted);
        end != nullptr) {
      return before_value() &&
             this->append(
                 {data.data(), static_cast<std::size_t>(end - data.data())}) &&
             after_value();
    }
    const auto result =
        std::to_chars(data.data(), data.data() + data.size() - 2, converted);
    if (result.ec != std::errc{})
      return this->fail(ErrorCode::conversion_error, "cannot format TOML float");
    char* end = result.ptr;
    // A non-integral binary64 value cannot roundtrip from an integer-only
    // decimal spelling. Only integral, finite values can need '.0'.
    if (std::isfinite(converted) && std::trunc(converted) == converted &&
        (std::abs(converted) < 10'000 ||
         std::string_view(data.data(),
                          static_cast<std::size_t>(end - data.data()))
                 .find_first_of("eE") == std::string_view::npos)) {
      *end++ = '.';
      *end++ = '0';
    }
    return before_value() &&
           this->append(
               {data.data(), static_cast<std::size_t>(end - data.data())}) &&
           after_value();
  }
  HOSQ_ALWAYS_INLINE auto write_boolean(bool value) -> bool {
    return this->ready() && before_value() &&
           this->append(value ? "true" : "false") && after_value();
  }
  auto write_null() -> bool {
    if (!this->ready()) return false;
    return this->fail(ErrorCode::unsupported_type, "TOML 1.0 has no null value");
  }
  auto write_binary(BytesView) -> bool {
    if (!this->ready()) return false;
    return this->fail(ErrorCode::unsupported_type,
                      "TOML 1.0 has no binary value");
  }
  auto write_semantic(LocalDateValue value) -> bool {
    if (!this->ready()) return false;
    if (!detail::valid_date(value)) return invalid_temporal();
    return write_temporal(detail::format_local_date(value));
  }
  auto write_semantic(LocalTimeValue value) -> bool {
    if (!this->ready()) return false;
    if (!detail::valid_time(value)) return invalid_temporal();
    return write_temporal(detail::format_local_time(value));
  }
  auto write_semantic(LocalDateTimeValue value) -> bool {
    if (!this->ready()) return false;
    if (!detail::valid_local_datetime(value)) return invalid_temporal();
    return write_temporal(detail::format_local_datetime(value));
  }
  auto write_semantic(OffsetDateTimeValue value) -> bool {
    if (!this->ready()) return false;
    if (!detail::valid_offset_datetime(value)) return invalid_temporal();
    return write_temporal(detail::format_offset_datetime(value));
  }
  auto write_semantic(InstantValue value) -> bool {
    if (!this->ready()) return false;
    OffsetDateTimeValue offset;
    if (!detail::valid_instant(value) ||
        !detail::instant_to_offset(value, offset))
      return invalid_temporal();
    return write_temporal(detail::format_offset_datetime(offset));
  }

 private:
  template <std::size_t Skip, std::size_t N>
  HOSQ_ALWAYS_INLINE auto append_literal_fragment(
      const std::array<char, N>& literal) -> bool {
    static_assert(Skip <= N);
    constexpr auto bytes = N - Skip;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    if constexpr (MaxOutput == std::numeric_limits<std::size_t>::max()) {
      const auto old_size = this->output_.size();
      if (bytes <= this->output_.capacity() - old_size) {
        // The source is an independent, fixed-size compile-time key.
        // This lets the compiler emit fixed-width copies into the suffix.
        this->output_.resize_and_overwrite(
            old_size + bytes,
            [&literal, old_size](char* out,
                                 std::size_t) noexcept -> std::size_t {
              std::memcpy(out + old_size, literal.data() + Skip, bytes);
              return old_size + bytes;
            });
        return true;
      }
    }
#endif
    return this->append({literal.data() + Skip, bytes});
  }

  static constexpr std::size_t kShortPlainBytes = 64;
  static HOSQ_ALWAYS_INLINE auto short_plain_ascii(std::string_view value)
      -> bool {
#if defined(__aarch64__) && defined(__ARM_NEON)
    while (value.size() >= 16) {
      uint8x16_t bytes;
      std::memcpy(&bytes, value.data(), sizeof(bytes));
      const auto non_printable = vorrq_u8(vcltq_u8(bytes, vdupq_n_u8(0x20)),
                                          vcgeq_u8(bytes, vdupq_n_u8(0x7f)));
      const auto escapes = vorrq_u8(vceqq_u8(bytes, vdupq_n_u8('"')),
                                    vceqq_u8(bytes, vdupq_n_u8('\\')));
      if (vmaxvq_u8(vorrq_u8(non_printable, escapes)) != 0) return false;
      value.remove_prefix(16);
    }
#endif
    for (const char byte : value)
      if (byte < 0x20 || byte >= 0x7f || byte == '"' || byte == '\\')
        return false;
    return true;
  }

  // In this magnitude range a fixed spelling is no longer than a scientific
  // spelling. The exact decimal of a multiple of one eighth has at most
  // three fractional digits, and any shorter unequal decimal is many ULPs
  // away. The spellings thus match general shortest to_chars plus TOML '.0'.
  static HOSQ_ALWAYS_INLINE auto write_short_eighths(char* out, double value)
      -> char* {
    constexpr double kLimit = 10'000;
    if (!(value > -kLimit && value < kLimit)) [[unlikely]]
      return nullptr;
    const double scaled = value * 8;
    const auto eighths = static_cast<std::int32_t>(scaled);
    if (static_cast<double>(eighths) != scaled) [[unlikely]]
      return nullptr;
    if (std::signbit(value)) *out++ = '-';
    const auto magnitude =
        static_cast<std::uint32_t>(eighths < 0 ? -eighths : eighths);
    out = write_integer_digits(out, out + 8, magnitude >> 3);
    constexpr std::array<std::string_view, 8> fractions{
        ".0", ".125", ".25", ".375", ".5", ".625", ".75", ".875"};
    const auto fraction = fractions[magnitude & 7];
    std::memcpy(out, fraction.data(), fraction.size());
    return out + fraction.size();
  }

  static constexpr auto kDecimalPairs = []() -> std::array<char, 200> {
    std::array<char, 200> pairs{};
    for (std::size_t i = 0; i < 100; ++i) {
      pairs[i * 2] = static_cast<char>('0' + i / 10);
      pairs[i * 2 + 1] = static_cast<char>('0' + i % 10);
    }
    return pairs;
  }();

  static HOSQ_ALWAYS_INLINE void decimal_pair(char* out, std::uint32_t v) {
    std::memcpy(out, kDecimalPairs.data() + v * 2, 2);
  }
  static HOSQ_ALWAYS_INLINE void decimal_block4(char* out, std::uint32_t v) {
    const auto high = v / 100;
    decimal_pair(out, high);
    decimal_pair(out + 2, v - high * 100);
  }
  static HOSQ_ALWAYS_INLINE void decimal_block8(char* out, std::uint32_t v) {
    const auto high = v / 10'000;
    decimal_block4(out, high);
    decimal_block4(out + 4, v - high * 10'000);
  }
  static HOSQ_ALWAYS_INLINE auto first_decimal_block(char* out, std::uint32_t v)
      -> char* {
    if (v >= 10'000) {
      const auto high = v / 10'000;
      out = leading_decimal4(out, high);
      decimal_block4(out, v - high * 10'000);
      return out + 4;
    }
    return leading_decimal4(out, v);
  }
  static HOSQ_ALWAYS_INLINE auto leading_decimal4(char* out, std::uint32_t v)
      -> char* {
    if (v >= 100) {
      const auto high = v / 100;
      if (high < 10) {
        *out++ = static_cast<char>('0' + high);
      } else {
        decimal_pair(out, high);
        out += 2;
      }
      decimal_pair(out, v - high * 100);
      return out + 2;
    }
    if (v < 10) {
      *out++ = static_cast<char>('0' + v);
      return out;
    }
    decimal_pair(out, v);
    return out + 2;
  }
  // Separate the non-padded leading group from one or two fixed-width
  // 10^8 tails. Constant divisors are lowered by the target compiler.
  // Form the magnitude in unsigned space, including INT64_MIN.
  template <std::integral T>
  static HOSQ_ALWAYS_INLINE auto write_integer_digits(char* out, char*, T v)
      -> char* {
    using U = std::make_unsigned_t<T>;
    auto magnitude = static_cast<U>(v);
    if constexpr (std::signed_integral<T>) {
      if (v < 0) {
        *out++ = '-';
        magnitude = static_cast<U>(U{0} - magnitude);
      }
    }
    if constexpr (sizeof(T) <= 2) {
      return first_decimal_block(out, static_cast<std::uint32_t>(magnitude));
    }
    constexpr auto kBlock =
        std::conditional_t<(sizeof(U) <= 4), std::uint32_t, std::uint64_t>{
            100'000'000};
    if (magnitude < kBlock)
      return first_decimal_block(out, static_cast<std::uint32_t>(magnitude));

    const auto high = magnitude / kBlock;
    const auto tail = static_cast<std::uint32_t>(magnitude - high * kBlock);
    if constexpr (sizeof(T) <= 4) {
      out = leading_decimal4(out, static_cast<std::uint32_t>(high));
    } else if (high < kBlock) {
      out = first_decimal_block(out, static_cast<std::uint32_t>(high));
    } else {
      const auto leading = static_cast<std::uint32_t>(high / kBlock);
      out = leading_decimal4(out, leading);
      decimal_block8(out, static_cast<std::uint32_t>(high - leading * kBlock));
      out += 8;
    }
    decimal_block8(out, tail);
    return out + 8;
  }
  auto write_string_unaliased(std::string_view value) -> bool {
    if (depth_ != 0 && !frames_[depth_ - 1].array && frames_[depth_ - 1].key) {
      auto& f = frames_[depth_ - 1];
      if (!f.insert_key(value))
        return this->fail(ErrorCode::duplicate_member,
                          "duplicate TOML output key");
      if (!f.root && f.count && !this->append(", ")) return false;
      if (!this->append_quoted_string(value) || !this->append(" = "))
        return false;
      f.key = false;
      return true;
    }
    return before_value() && this->append_quoted_string(value) && after_value();
  }
  auto invalid_temporal() -> bool {
    return this->fail(ErrorCode::out_of_range,
                      "invalid or unrepresentable TOML date/time");
  }
  auto write_temporal(std::string_view text) -> bool {
    return before_value() && this->append(text) && after_value();
  }
  friend Base;
  HOSQ_ALWAYS_INLINE void write_structure(TokenType type) {
    if (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) {
      if (depth_ >= MaxDepth) [[unlikely]] {
        this->fail(ErrorCode::depth_limit_exceeded, "TOML writer depth");
        return;
      }
      const bool array = type == TokenType::ArrayBegin;
      const bool root = depth_ == 0;
      if (root) {
        if (root_ || array) {
          this->fail(ErrorCode::unsupported_type, "TOML root must be one table");
          return;
        }
      } else if (!before_value() || !this->byte(array ? '[' : '{'))
        return;
      if (depth_ == frames_.size()) frames_.emplace_back();
      frames_[depth_++].reset(array, root);
      return;
    }
    if (type == TokenType::ObjectEnd || type == TokenType::ArrayEnd) {
      const bool array = type == TokenType::ArrayEnd;
      if (depth_ == 0 || frames_[depth_ - 1].array != array ||
          (!array && !frames_[depth_ - 1].key)) [[unlikely]] {
        this->fail(ErrorCode::invalid_state,
                   "mismatched or incomplete TOML container");
        return;
      }
      const bool root = frames_[depth_ - 1].root;
      if (!root && !this->byte(array ? ']' : '}')) return;
      --depth_;
      (void)after_value();
      return;
    }
    if (type == TokenType::End) {
      if (!root_ || depth_ != 0) [[unlikely]] {
        this->fail(ErrorCode::invalid_state, "unfinished TOML document");
        return;
      }
      this->finished_ = true;
      return;
    }
    this->fail(ErrorCode::invalid_token, "unexpected TOML writer token");
  }

 private:
  HOSQ_ALWAYS_INLINE auto before_value() -> bool {
    if (depth_ == 0) [[unlikely]]
      return this->fail(ErrorCode::unsupported_type,
                        "TOML root must be a table");
    const auto& f = frames_[depth_ - 1];
    if (!f.array && f.key) [[unlikely]]
      return this->fail(ErrorCode::type_mismatch,
                        "TOML object key must be a string");
    if (f.array && f.count) return this->append(", ");
    return true;
  }
  HOSQ_ALWAYS_INLINE auto after_value() -> bool {
    if (depth_ == 0) {
      root_ = true;
      return true;
    }
    auto& f = frames_[depth_ - 1];
    f.key = true;
    ++f.count;
    if (f.root) return this->byte('\n');
    return true;
  }
  std::vector<Frame> frames_;
  std::size_t depth_ = 0;
  bool root_ = false;
};
}  // namespace hosq::toml
namespace hosq {
template <std::size_t D, std::size_t O>
struct WriterTraits<toml::Writer<D, O>> {
  static constexpr Format format = Format::toml;
  static constexpr bool is_binary_format = false;
  template <StringLiteral Name>
  static HOSQ_ALWAYS_INLINE auto write_key(toml::Writer<D, O>& writer) -> bool {
    return writer.template write_const_key<Name>();
  }
};
static_assert(WriterConcept<toml::Writer<>>);
}  // namespace hosq
