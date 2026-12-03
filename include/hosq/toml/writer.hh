#pragma once

#include <unordered_set>
#include <vector>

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
    auto insert_const_key(std::string_view k) -> bool {
      if (keys.empty() && small_keys.empty()) [[likely]] {
        for (std::size_t i = 0; i < const_key_count; ++i)
          if (const_keys[i] == k) return false;
        if (const_key_count < const_keys.size()) [[likely]] {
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
    if (!this->ready() || !this->valid_string(value)) return false;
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
      if (!f.insert_const_key(view)) [[unlikely]]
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
        const std::size_t off = (!f.root && f.count) ? 0 : 2;
        if (!this->append({kQuotedEq.data() + off, kQuotedEq.size() - off}))
          return false;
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
    char data[128];
    const auto result = std::to_chars(data, data + sizeof(data) - 2, converted);
    if (result.ec != std::errc{})
      return this->fail(ErrorCode::conversion_error, "cannot format TOML float");
    char* end = result.ptr;
    const std::string_view text(data, static_cast<std::size_t>(end - data));
    if (std::isfinite(converted) &&
        text.find_first_of(".eE") == std::string_view::npos) {
      *end++ = '.';
      *end++ = '0';
    }
    return before_value() &&
           this->append({data, static_cast<std::size_t>(end - data)}) &&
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
  // Convert up to four digits as decimal pairs. Use to_chars for longer values.
  static HOSQ_ALWAYS_INLINE auto write_integer_digits(char* out, char* end,
                                                      std::int64_t v) -> char* {
    constexpr std::int64_t kShortLimit = 10000;
    if (v <= -kShortLimit || v >= kShortLimit)
      return std::to_chars(out, end, v).ptr;
    if (v < 0) {
      *out++ = '-';
      v = -v;
    }
    unsigned value = static_cast<unsigned>(v);
    static constexpr auto kPairs = [] {
      std::array<char, 200> pairs{};
      for (unsigned i = 0; i < 100; ++i) {
        pairs[i * 2] = static_cast<char>('0' + i / 10);
        pairs[i * 2 + 1] = static_cast<char>('0' + i % 10);
      }
      return pairs;
    }();
    if (value >= 100) {
      const auto high = value / 100;
      value -= high * 100;
      if (high < 10)
        *out++ = static_cast<char>('0' + high);
      else {
        std::memcpy(out, kPairs.data() + high * 2, 2);
        out += 2;
      }
    } else if (value < 10) {
      *out++ = static_cast<char>('0' + value);
      return out;
    }
    std::memcpy(out, kPairs.data() + value * 2, 2);
    return out + 2;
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
