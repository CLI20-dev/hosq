#pragma once

#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "hosq/detail/compiler.hh"
#include "hosq/detail/frame_stack.hh"
#include "hosq/detail/utf8.hh"
#include "hosq/detail/wire_integer.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/value_types.hh"

namespace hosq::detail {

// A specialized binary member decoder has already consumed the key and
// restored the cursor. Use the normal token reader for the value only.
template <class Ctx, class Value, class Reader>
HOSQ_COLD_NOINLINE auto decode_binary_member_with_token_reader(
    Value& val, Reader& reader, typename Reader::state_type& state) -> bool {
  if (!reader.next_token(state)) return false;
  if constexpr (std::is_void_v<typename Value::storage_type>) {
    Ctx ctx{reader, state};
    val.decode(ctx);
  } else {
    Ctx ctx{val.value(), reader, state};
    val.decode(ctx);
  }
  return !state.failure;
}

#if ((defined(__x86_64__) && defined(__AVX2__)) ||     \
     (defined(__aarch64__) && defined(__ARM_NEON))) && \
    defined(__cpp_lib_string_resize_and_overwrite)
template <class Slot>
#if defined(__aarch64__) && defined(__ARM_NEON)
// Expose the freshly constructed string to libc++ so it can omit the
// reallocation and old-buffer copy from resize_and_overwrite.
[[gnu::flatten]]
#endif
[[gnu::noinline]] auto copy_new_binary_owned_string(Slot& slot,
                                                    std::string_view input)
    -> bool {
  bool valid = false;
#if defined(__cpp_exceptions)
  try {
#endif
    slot.emplace().resize_and_overwrite(
        input.size(), [&](char* out, std::size_t n) {
          valid = copy_valid_long_binary_utf8(input, out);
          return n;
        });
#if defined(__cpp_exceptions)
  } catch (...) {
    // Preserve validation-before-allocation behavior if allocation fails.
    slot.reset();
    if (!valid_binary_owned_utf8(input)) return false;
    throw;
  }
#endif
  if (!valid) slot.reset();
  return valid;
}
#endif

template <class Slot>
inline auto read_new_binary_owned_string(Slot& slot, std::string_view input)
    -> bool {
  if (slot.has_value()) return false;
#if ((defined(__x86_64__) && defined(__AVX2__)) ||     \
     (defined(__aarch64__) && defined(__ARM_NEON))) && \
    defined(__cpp_lib_string_resize_and_overwrite)
  // Bound the speculative allocation; other sizes validate before copying.
  if (input.size() >= 1024 && input.size() <= 8192)
    return copy_new_binary_owned_string(slot, input);
#endif
  if (!valid_binary_owned_utf8(input)) return false;
  slot.emplace(input.data(), input.size());
  return true;
}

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
// Counted binary formats use the high bits for the map kind and key phase.
// All-ones in the remaining field denotes an indefinite CBOR container.
struct PackedCountedFrame {
  static constexpr auto map_bit = std::uint64_t{1} << 63;
  static constexpr auto value_bit = std::uint64_t{1} << 62;
  static constexpr auto count_mask = value_bit - 1;
  static constexpr auto indefinite = std::numeric_limits<std::uint64_t>::max();

  std::uint64_t bits;
  static constexpr auto counted(TokenType end, std::uint64_t count)
      -> PackedCountedFrame {
    assert(count == indefinite || count < count_mask);
    return {(end == TokenType::ObjectEnd ? map_bit : 0) |
            (count == indefinite ? count_mask : count)};
  }
  [[nodiscard]] auto end() const noexcept -> TokenType {
    return (bits & map_bit) ? TokenType::ObjectEnd : TokenType::ArrayEnd;
  }
  [[nodiscard]] auto count() const noexcept -> std::uint64_t {
    return bits & count_mask;
  }
  [[nodiscard]] auto remaining() const noexcept -> std::uint64_t {
    const auto n = count();
    return n == count_mask ? indefinite : n;
  }
  auto set_remaining(std::uint64_t count) noexcept -> void {
    assert(count < count_mask);
    bits = (bits & ~count_mask) | count;
  }
  // Only nonempty definite frames reach here, so no borrow touches the flags.
  auto consume() noexcept -> void { --bits; }
  [[nodiscard]] auto key() const noexcept -> bool {
    return (bits & value_bit) == 0;
  }
  auto toggle_key() noexcept -> void { bits ^= value_bit; }
};
static_assert(sizeof(PackedCountedFrame) == sizeof(std::uint64_t));

template <class Frames>
struct BasicNativeState {
  std::string_view input;
  std::size_t pos = 0;
  bool started = false;
  Frames frames;
  Token token{0, 0, TokenType::End, 0};
  NativeScalar scalar;
  std::uint8_t binary_subtype = 0;
  std::uint8_t scalar_marker = 0;
  mutable ErrorInfo failure = ErrorInfo::ok();
  struct Checkpoint {
    std::size_t pos;
    bool started;
    Frames frames;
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
struct NativeState : BasicNativeState<std::vector<NativeFrame>> {};

template <class State>
struct BasicNativeReaderAccess {
  using input_type = std::string_view;
  using state_type = State;
  using native_reader_access_type = BasicNativeReaderAccess;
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
    return wire_integer::load(reinterpret_cast<const unsigned char*>(p), n,
                              little);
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

using NativeReaderAccess = BasicNativeReaderAccess<NativeState>;

template <class Frame, std::size_t MaxDepth, FrameStorage Storage>
using NativeFrameReaderAccess =
    BasicNativeReaderAccess<
        BasicNativeState<FrameStack<Frame, MaxDepth, Storage>>>;

// Inherited native protocols keep diagnostics lightweight until the public edge.
// An override or overload must retain the custom reader compatibility path.
template <class R>
using NativeAccessFor = typename R::native_reader_access_type;

template <class R>
  requires requires { typename NativeAccessFor<R>; } &&
           std::derived_from<R, NativeAccessFor<R>> &&
           std::same_as<decltype(&R::error),
                        decltype(&NativeAccessFor<R>::error)> &&
           std::same_as<decltype(&R::report_error),
                        decltype(&NativeAccessFor<R>::report_error)>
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
template <class>
struct ScalarCodecImpl;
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

// The scalar codec and the composed string pipeline have the same checked
// native read for binary formats. Text readers retain their own escape rules.
template <class Pipe>
struct BinaryOwnedStringPipeline : IsOwnedTypedStringPipeline<Pipe> {};

template <auto Scan, auto Codec, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           std::same_as<std::remove_cvref_t<decltype(Codec)>,
                        decode::detail::ScalarCodecImpl<std::string>> &&
           std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::OnceImpl>)
struct BinaryOwnedStringPipeline<Pipeline<Scan, Codec, Store>> : std::true_type {
  static constexpr bool is_once = true;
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
