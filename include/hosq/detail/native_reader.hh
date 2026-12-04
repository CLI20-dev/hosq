#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "hosq/detail/utf8.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/value_types.hh"

namespace hosq::detail {
// Scalar contexts for formats whose numbers are already typed on the wire.
enum class NativeContext : std::uint8_t {
  none,
  string,
  number,
  boolean,
  null,
  binary,
  extension,
  datetime
};
using NativeScalar =
    std::variant<std::monostate, std::int64_t, std::uint64_t, double, bool>;
struct NativeFrame {
  TokenType end;
  bool key = true;
  std::uint8_t marker = 0;
  // A BSON document is at most INT32_MAX bytes, hence never that many items.
  std::uint32_t index = 0;
  // CBOR/MessagePack count remaining items; BSON uses an absolute byte limit.
  union {
    std::uint64_t remaining;
    std::size_t limit;
  };
  static constexpr auto counted(TokenType end, std::uint64_t n) -> NativeFrame {
    return {.end = end, .remaining = n};
  }
  static constexpr auto bounded(TokenType end, std::size_t limit)
      -> NativeFrame {
    return {.end = end, .limit = limit};
  }
};
struct NativeState {
  std::string_view input;
  std::size_t pos = 0;
  bool started = false;
  std::vector<NativeFrame> frames;
  Token token{0, 0, TokenType::End, 0};
  NativeScalar scalar;
  std::uint8_t binary_subtype = 0;
  std::uint8_t scalar_marker = 0;
  mutable ErrorInfo failure = ErrorInfo::ok();
  struct Checkpoint {
    std::size_t pos;
    bool started;
    std::vector<NativeFrame> frames;
    Token token;
    NativeScalar scalar;
    std::uint8_t binary_subtype;
    std::uint8_t scalar_marker;
  };
  auto checkpoint() const -> Checkpoint {
    return {pos, started, frames, token, scalar, binary_subtype, scalar_marker};
  }
  void rollback(Checkpoint c) {
    pos = c.pos;
    started = c.started;
    frames = std::move(c.frames);
    token = c.token;
    scalar = c.scalar;
    binary_subtype = c.binary_subtype;
    scalar_marker = c.scalar_marker;
  }
};
struct NativeReaderAccess {
  using input_type = std::string_view;
  using state_type = NativeState;
  void reset(state_type& s, input_type in) const {
    s = {};
    s.input = in;
  }
  auto current_token(const state_type& s) const -> const Token& {
    return s.token;
  }
  auto input(const state_type& s) const -> BytesView {
    return BytesView::from_string_view(s.input);
  }
  void report_error(const state_type& s, Error e) const {
    if (s.failure.is_ok()) s.failure = e;
  }
  void clear_error(const state_type& s) const noexcept {
    s.failure = ErrorInfo::ok();
  }
  auto error(const state_type& s) const -> Error {
    return static_cast<Error>(s.failure);
  }
  auto read_semantic(const state_type& s, SemanticNumber& output) const -> bool {
    if (s.failure) return false;
    bool numeric = false;
    if (s.token.type == TokenType::Scalar &&
        s.token.context == static_cast<std::uint8_t>(NativeContext::number)) {
      std::visit(
          [&](auto value) {
            using V = decltype(value);
            if constexpr (std::same_as<V, std::int64_t> ||
                          std::same_as<V, std::uint64_t> ||
                          std::same_as<V, double>) {
              output.value = value;
              output.negative_integer = false;
              numeric = true;
            }
          },
          s.scalar);
    }
    if (!numeric)
      report_error_info(s, {ErrorCode::type_mismatch, s.token.offset,
                            "expected numeric scalar"});
    return numeric;
  }
  auto read_semantic(const state_type& s, bool& output) const -> bool {
    if (s.failure) return false;
    if (s.token.type == TokenType::Scalar &&
        s.token.context == static_cast<std::uint8_t>(NativeContext::boolean)) {
      if (const auto* value = std::get_if<bool>(&s.scalar)) {
        output = *value;
        return true;
      }
    }
    report_error_info(s, {ErrorCode::type_mismatch, s.token.offset,
                          "expected boolean scalar"});
    return false;
  }
  auto read_semantic(const state_type& s, std::nullptr_t&) const -> bool {
    if (s.failure) return false;
    if (s.token.type == TokenType::Scalar &&
        s.token.context == static_cast<std::uint8_t>(NativeContext::null))
      return true;
    report_error_info(
        s, {ErrorCode::type_mismatch, s.token.offset, "expected null"});
    return false;
  }
  auto read_string_source(const state_type& s, std::string_view& output) const
      -> bool {
    output = {};
    if (s.failure) return false;
    if (s.token.type != TokenType::Scalar ||
        s.token.context != static_cast<std::uint8_t>(NativeContext::string)) {
      report_error_info(
          s, {ErrorCode::type_mismatch, s.token.offset, "expected string"});
      return false;
    }
    output = s.input.substr(s.token.offset, s.token.length);
    return true;
  }
  auto read_string(const state_type& s, std::string& output) const -> bool {
    output.clear();
    if (s.failure) return false;
    if (s.token.type != TokenType::Scalar ||
        s.token.context != static_cast<std::uint8_t>(NativeContext::string)) {
      report_error_info(
          s, {ErrorCode::type_mismatch, s.token.offset, "expected string"});
      return false;
    }
    const auto text = s.input.substr(s.token.offset, s.token.length);
    const auto invalid = invalid_utf8_offset(text);
    if (invalid != text.size()) {
      report_error_info(s, {ErrorCode::invalid_utf8, s.token.offset + invalid,
                            "invalid string UTF-8"});
      return false;
    }
    output = text;
    return true;
  }
  auto read_bytes(const state_type& s, BytesValue& output) const -> bool {
    output = {};
    if (s.failure) return false;
    if (s.token.type != TokenType::Scalar ||
        s.token.context != static_cast<std::uint8_t>(NativeContext::binary)) {
      report_error_info(s, {ErrorCode::type_mismatch, s.token.offset,
                            "expected binary value"});
      return false;
    }
    const auto payload = s.input.substr(s.token.offset, s.token.length);
    output.value.reserve(payload.size());
    for (unsigned char byte : payload)
      output.value.push_back(static_cast<std::byte>(byte));
    output.subtype = s.binary_subtype;
    return true;
  }

 protected:
  static void report_error_info(const state_type& s, ErrorInfo error) {
    if (s.failure.is_ok()) s.failure = error;
  }
  static auto fail(state_type& s, ErrorCode code, std::string_view why) -> bool {
    if (s.failure.is_ok()) s.failure = ErrorInfo{code, s.pos, why};
    s.token = {s.pos, 0, TokenType::Error, 0};
    return false;
  }
  static auto need(state_type& s, std::size_t count, std::size_t limit) -> bool {
    if (s.pos > limit || count > limit - s.pos)
      return fail(s, ErrorCode::unexpected_eof, "truncated value");
    return true;
  }
  static auto uint_bytes(state_type& s, unsigned n, bool little = false)
      -> std::uint64_t {
    const char* p = s.input.data() + s.pos;
    s.pos += n;
    if constexpr (std::endian::native == std::endian::little) {
      if (n == 1) return static_cast<unsigned char>(*p);
      if (n == 2) {
        std::uint16_t v;
        std::memcpy(&v, p, 2);
        return little ? v : static_cast<std::uint16_t>((v >> 8) | (v << 8));
      }
      if (n == 4) {
        std::uint32_t v;
        std::memcpy(&v, p, 4);
        if (!little) {
          v = ((v & 0x000000ffU) << 24) | ((v & 0x0000ff00U) << 8) |
              ((v & 0x00ff0000U) >> 8) | ((v & 0xff000000U) >> 24);
        }
        return v;
      }
      if (n == 8) {
        std::uint64_t v;
        std::memcpy(&v, p, 8);
        if (!little) {
          v = ((v & 0x00000000000000ffULL) << 56) |
              ((v & 0x000000000000ff00ULL) << 40) |
              ((v & 0x0000000000ff0000ULL) << 24) |
              ((v & 0x00000000ff000000ULL) << 8) |
              ((v & 0x000000ff00000000ULL) >> 8) |
              ((v & 0x0000ff0000000000ULL) >> 24) |
              ((v & 0x00ff000000000000ULL) >> 40) |
              ((v & 0xff00000000000000ULL) >> 56);
        }
        return v;
      }
    }
    std::uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) {
      const auto b = static_cast<unsigned char>(p[i]);
      if (little)
        v |= std::uint64_t(b) << (8 * i);
      else
        v = (v << 8) | b;
    }
    return v;
  }
  static auto signed_bits(std::uint64_t bits, unsigned n) -> std::int64_t {
    if (n < 8 && (bits & (std::uint64_t{1} << (n * 8 - 1))))
      bits |= ~std::uint64_t{0} << (n * 8);
    return std::bit_cast<std::int64_t>(bits);
  }
  static void scalar_token(state_type& s, std::size_t start,
                           NativeContext context) {
    s.token = {start, s.pos - start, TokenType::Scalar,
               static_cast<std::uint8_t>(context)};
  }
};

// Inherited native protocols keep diagnostics lightweight until the public edge.
// An override or overload must retain the custom reader compatibility path.
template <class R>
  requires std::derived_from<R, NativeReaderAccess> &&
           std::same_as<decltype(&R::error),
                        decltype(&NativeReaderAccess::error)> &&
           std::same_as<decltype(&R::report_error),
                        decltype(&NativeReaderAccess::report_error)>
struct ReaderErrorAccess<R> {
  template <class State>
  static auto get(const R&, const State& state) -> ErrorState {
    return {state.failure.code};
  }
  template <class State>
  static void report(const R&, const State& state, ErrorInfo error) {
    if (state.failure.is_ok()) state.failure = error;
  }
};

// Checked conversions preserve integer precision and reject fractional floats
// for integer schemas. No floating-to-integer cast happens before range checks.
struct NativeDecodeNumber {
  template <class T, class Context>
  auto operator()(const ScalarView&, const Context& ctx) const -> T {
    auto& s = ctx.reader_state();
    T out{};
    bool numeric = false;
    bool fits = false;
    if (s.token.context == static_cast<std::uint8_t>(NativeContext::number)) {
      std::visit(
          [&](auto v) {
            using V = decltype(v);
            if constexpr (std::same_as<V, std::int64_t> ||
                          std::same_as<V, std::uint64_t> ||
                          std::same_as<V, double>) {
              numeric = true;
              if constexpr (std::integral<T> && std::integral<V>) {
                fits = std::in_range<T>(v);
              } else if constexpr (std::integral<T>) {
                // Powers of two give exact exclusive upper bounds, including
                // uint64.
                const double upper =
                    std::ldexp(1.0, std::numeric_limits<T>::digits);
                const double lower = std::is_signed_v<T> ? -upper : 0.0;
                fits = std::isfinite(v) && std::trunc(v) == v && v >= lower &&
                       v < upper;
              } else {
                fits = !std::isfinite(static_cast<double>(v)) ||
                       (static_cast<long double>(v) >=
                            -std::numeric_limits<T>::max() &&
                        static_cast<long double>(v) <=
                            std::numeric_limits<T>::max());
              }
              if (fits) out = static_cast<T>(v);
            }
          },
          s.scalar);
    }
    if (!numeric || !fits)
      report_reader_error(
          ctx.reader(), s,
          {numeric ? ErrorCode::out_of_range : ErrorCode::type_mismatch,
           s.token.offset, "expected representable number"});
    return out;
  }
};
struct NativeDecodeNumberInto {
  template <class T, class Context>
  void operator()(const ScalarView& view, const Context& ctx) const {
    auto value = NativeDecodeNumber{}.template operator()<T>(view, ctx);
    if (reader_error(ctx.reader(), ctx.reader_state()).is_ok())
      ctx.value() = value;
  }
};
struct NativeDecodeBoolean {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx) const -> bool {
    auto& s = ctx.reader_state();
    if (s.token.context == static_cast<std::uint8_t>(NativeContext::boolean))
      return std::get<bool>(s.scalar);
    report_reader_error(
        ctx.reader(), s,
        {ErrorCode::type_mismatch, s.token.offset, "expected boolean"});
    return false;
  }
};
struct NativeDecodeStringView {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx) const
      -> std::string_view {
    auto& s = ctx.reader_state();
    if (s.token.context == static_cast<std::uint8_t>(NativeContext::string))
      return s.input.substr(s.token.offset, s.token.length);
    report_reader_error(
        ctx.reader(), s,
        {ErrorCode::type_mismatch, s.token.offset, "expected string"});
    return {};
  }
};
}  // namespace hosq::detail

namespace hosq::decode::detail {
struct StringSourceImpl;
template <Format>
struct UnescapeStringImpl;
template <class, bool>
struct TypedNumberImpl;
template <::hosq::detail::ElemT E>
struct TypedArrayImpl;
}  // namespace hosq::decode::detail

namespace hosq::validate::detail {
struct Utf8Impl;
}  // namespace hosq::validate::detail

namespace hosq::store::detail {
struct OnceImpl;
struct AssignImpl;
}  // namespace hosq::store::detail

namespace hosq::scan::detail {
struct ScanScalar;
}  // namespace hosq::scan::detail

namespace hosq::detail {
template <class>
struct ConstructFn;

template <class Pipe>
struct IsOwnedTypedStringPipeline : std::false_type {};

template <auto Scan, auto Src, auto Make, auto JsonUnesc, auto TomlUnesc,
          auto YamlUnesc, auto Utf8, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           std::same_as<std::remove_cvref_t<decltype(Src)>,
                        decode::detail::StringSourceImpl> &&
           std::same_as<std::remove_cvref_t<decltype(Make)>,
                        ConstructFn<std::string>> &&
           std::same_as<std::remove_cvref_t<decltype(JsonUnesc)>,
                        decode::detail::UnescapeStringImpl<Format::json>> &&
           std::same_as<std::remove_cvref_t<decltype(TomlUnesc)>,
                        decode::detail::UnescapeStringImpl<Format::toml>> &&
           std::same_as<std::remove_cvref_t<decltype(YamlUnesc)>,
                        decode::detail::UnescapeStringImpl<Format::yaml>> &&
           std::same_as<std::remove_cvref_t<decltype(Utf8)>,
                        validate::detail::Utf8Impl> &&
           (std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::OnceImpl> ||
            std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::AssignImpl>))
struct IsOwnedTypedStringPipeline<
    Pipeline<Scan, Src, Make, JsonUnesc, TomlUnesc, YamlUnesc, Utf8, Store>>
    : std::true_type {
  static constexpr bool is_once =
      std::same_as<std::remove_cvref_t<decltype(Store)>,
                   store::detail::OnceImpl>;
};

template <class Pipe>
struct TypedNumScalarPipeInfo {
  static constexpr bool value = false;
};

template <auto Scan, auto Num, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::AssignImpl>)
struct TypedNumScalarPipeInfo<Pipeline<Scan, Num, Store>> {
  template <class T>
  struct Extract : std::false_type {};
  template <class T, bool F>
  struct Extract<decode::detail::TypedNumberImpl<T, F>> : std::true_type {
    using elem_type = T;
    static constexpr bool floating = F;
  };
  using info = Extract<std::remove_cvref_t<decltype(Num)>>;
  static constexpr bool value = info::value;
};

template <class Pipe>
struct TypedNumArrayPipelineInfo {
  static constexpr bool value = false;
};

template <auto Arr, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::OnceImpl> ||
           std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::AssignImpl>)
struct TypedNumArrayPipelineInfo<Pipeline<Arr, Store>> {
  template <class T>
  struct ExtractArr : std::false_type {};
  template <ElemT E>
    requires(TypedNumScalarPipeInfo<typename E::decoder_type>::value)
  struct ExtractArr<decode::detail::TypedArrayImpl<E>> : std::true_type {
    using scalar_info =
        typename TypedNumScalarPipeInfo<typename E::decoder_type>::info;
    using elem_type = typename scalar_info::elem_type;
    static constexpr bool floating = scalar_info::floating;
  };
  using info = ExtractArr<std::remove_cvref_t<decltype(Arr)>>;
  static constexpr bool value = info::value;
  static constexpr bool is_once =
      std::same_as<std::remove_cvref_t<decltype(Store)>,
                   store::detail::OnceImpl>;
};
}  // namespace hosq::detail
