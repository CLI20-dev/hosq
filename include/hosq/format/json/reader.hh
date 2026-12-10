#pragma once

#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <list>
#include <optional>
#include <string_view>
#include <unordered_set>

#include "hosq/context.hh"
#include "hosq/detail/as_tuple.hh"
#include "hosq/detail/byte_data.hh"
#include "hosq/detail/compiler.hh"
#include "hosq/detail/conversion/number_parse.hh"
#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/entry.hh"
#include "hosq/error.hh"
#include "hosq/format/json/detail/dom_key_jit.hh"
#include "hosq/format/json/detail/scalar_codec.hh"
#include "hosq/frame_storage.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/detail/typed_pipeline_traits.hh"
#include "hosq/pipeline/dom.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/typed_containers.hh"
#include "hosq/pipeline/typed_decode.hh"
#include "hosq/pipeline/validate.hh"
#include "hosq/reader_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::json::detail {

constexpr auto plain_member_key(std::string_view key) -> bool;

template <class Reader, StringLiteral Key, bool Scanned = false>
struct MemberInput;
template <class Reader>
struct ScalarInput;
template <class Reader>
struct ArrayInput;

}  // namespace hosq::json::detail

namespace hosq {
namespace json {

// Padded modes require the named number of readable zero bytes after the
// logical input. No address alignment, mutation or ownership is required.
enum class InputPadding : std::uint8_t {
  none = 0,
  zero_padded_4 = 4,
  zero_padded_8 = 8
};

// This is a compile-time whitespace hint. Every mode accepts all JSON
// whitespace; it only selects the local fast path at a token boundary.
enum class WhitespaceMode : std::uint8_t { Pretty, Compact, Auto };

enum class JsonFastExpect : std::uint8_t {
  value,
  value_or_end,
  key_or_end,
  colon_delimiter,
  comma_delimiter,
};

template <std::size_t MaxDepth, FrameStorage StorageMode>
struct JsonFastReaderCheckpoint {
  const char* pos{};
  std::size_t ctx_size{};
  JsonFastExpect expect{};

  struct FixedSnapshot {
    std::array<std::uint8_t, MaxDepth> frames;
    Token token;
  };

  struct NoSnapshot {};

  [[no_unique_address]] std::conditional_t<StorageMode == FrameStorage::fixed,
                                           FixedSnapshot, NoSnapshot> snapshot{};
};

template <std::size_t MaxDepth, FrameStorage StorageMode>
struct JsonFastReaderState {
  const char* begin{nullptr};
  mutable const char* pos{nullptr};
  const char* end{nullptr};

  std::string_view input_view{};

  Token current{
      .offset = 0,
      .length = 0,
      .type = TokenType::End,
      .context = static_cast<std::uint8_t>(JsonTokenContext::none),
  };

  std::array<std::uint8_t, MaxDepth> ctx_stack{};
  std::size_t ctx_size{0};

  JsonFastExpect expect{JsonFastExpect::value};
  mutable hosq::detail::ErrorInfo last_error{hosq::detail::ErrorInfo::ok()};
  mutable bool error_flag{false};
  mutable Token error_token{
      .offset = 0,
      .length = 0,
      .type = TokenType::Error,
      .context = 0,
  };

  [[nodiscard]] auto checkpoint() const noexcept
      -> JsonFastReaderCheckpoint<MaxDepth, StorageMode>;

  auto rollback(
      const JsonFastReaderCheckpoint<MaxDepth, StorageMode>& cp) noexcept
      -> void;
};

template <std::size_t MaxDepth = 128, InputPadding Padding = InputPadding::none,
          WhitespaceMode Mode = WhitespaceMode::Auto,
          FrameStorage StorageMode = FrameStorage::dynamic>
class FastReader
    : public ReaderBase<FastReader<MaxDepth, Padding, Mode, StorageMode>> {
 public:
  static constexpr bool zero_allocation_reader =
      StorageMode == FrameStorage::fixed;
  static constexpr auto input_padding = Padding;
  static constexpr auto whitespace_mode = Mode;
  static constexpr std::size_t padding_bytes = static_cast<std::size_t>(Padding);
  using input_type = std::string_view;
  using state_type = JsonFastReaderState<MaxDepth, StorageMode>;

  FastReader() = default;

  // The concrete object lives throughout the callback. Its pointer must not
  // escape. State is shared, so cursor/error/checkpoint semantics are unchanged.
  template <class Function>
    requires(Mode == WhitespaceMode::Auto)
  HOSQ_ALWAYS_INLINE auto with_reader(state_type& state,
                                      Function&& function) const
      -> decltype(auto);

  HOSQ_ALWAYS_INLINE auto reset(state_type& st, input_type input) const noexcept
      -> void;

  HOSQ_ALWAYS_INLINE auto next_token_impl(state_type& st) const noexcept -> bool;

  // A hint only selects a fast path. A custom pipeline may have advanced the
  // reader itself, so unexpected states still use the original state machine.
  template <Expect E, JsonTokenContext Kind = JsonTokenContext::none>
  HOSQ_ALWAYS_INLINE auto next_token_impl(state_type& st) const noexcept -> bool;

  // These callers have a static position proof. Validate the input directly;
  // there is no runtime expect load, switch, or advisory-state guard here.
  template <ReadPosition Position>
  HOSQ_ALWAYS_INLINE auto next_token_impl(state_type& st) const noexcept -> bool;

 private:
  // Clear a previous failure when a subsequent reader operation succeeds.
  static HOSQ_ALWAYS_INLINE void clear_success_error(state_type& st) noexcept;

  template <StringLiteral Key, int CommaHint = -1>
  HOSQ_ALWAYS_INLINE auto const_member_start(
      const state_type& st, const char** key_end = nullptr) const -> const char*;

  friend struct ext::EntryInput<FastReader>;

  static consteval auto builtin_member_skip() -> bool;

  HOSQ_ALWAYS_INLINE auto select_projection_key(state_type& st,
                                                const char* first,
                                                std::size_t length) const
      -> void;

 public:
  // A successful probe performs the normal key/value transition without
  // materializing an intermediate key token. A miss leaves all state intact.
  template <StringLiteral Key, int CommaHint = -1>
  HOSQ_ALWAYS_INLINE auto try_read_const_member(state_type& st) const -> bool;

  // A hit establishes the pending-member phase encoded by MemberInput.
  // Projected entries expose the same resolved key as ordinary key lookup.
  template <StringLiteral Key, bool Projected = false, int CommaHint = -1>
  HOSQ_ALWAYS_INLINE auto begin_const_scalar_member(state_type& st) const
      -> bool;

  HOSQ_ALWAYS_INLINE auto begin_projection_scalar_member(state_type& st,
                                                         const char* p) const
      -> bool;

  HOSQ_ALWAYS_INLINE auto begin_projection_container_member(state_type& st,
                                                            const char* p) const
      -> bool;

  HOSQ_ALWAYS_INLINE void materialize_scalar_member(state_type& st) const;

  // These value operations require the pending-member phase established by
  // begin_const_scalar_member. A miss leaves it intact for materialization.
  HOSQ_ALWAYS_INLINE auto try_read_member_string_view(
      state_type& st, std::string_view& value) const -> bool;

  HOSQ_ALWAYS_INLINE auto try_read_member_boolean(state_type& st,
                                                  bool& value) const -> bool;

  template <class T>
  HOSQ_ALWAYS_INLINE auto try_read_member_number(state_type& st, T& value) const
      -> bool;

  // Optional transactional operation for an exact built-in numeric collect.
  // The ordinary Collect path remains responsible for every diagnostic: a
  // miss leaves both the Reader state and output untouched.
  template <class T, std::size_t N>
    requires decode::detail::Number<T>
  HOSQ_ALWAYS_INLINE auto try_read_number_array(state_type& st,
                                                std::array<T, N>& value) const
      -> bool;

  template <class... Handlers, class ScanKey, bool DeferredKey>
  HOSQ_ALWAYS_INLINE auto match_const_key(state_type& st,
                                          std::tuple<Handlers...>& handlers,
                                          ScanKey scan_key,
                                          std::bool_constant<DeferredKey>) const
      -> bool;

  static HOSQ_ALWAYS_INLINE auto is_round_to_nearest() noexcept -> bool;

  // Exact IEEE-754 fast path for short decimal floats without exponent
  // (up to 15 significant digits, 1..15 fractional digits: both mantissa < 2^53
  // and 10^frac_digits <= 10^15 are exact in binary64). Use the configured
  // backend when division would follow a different rounding mode.
  static HOSQ_ALWAYS_INLINE auto try_parse_short_decimal(
      const char* first, const char* end, double& out,
      const char*& parsed_end) noexcept -> bool;

  // Keep integer digits inline; use the shared backend for exceptional input.
  // Float/double use JSON from_chars over the full remaining bounded input.
  template <class T>
  static HOSQ_ALWAYS_INLINE auto parse_number(const char* first, const char* end,
                                              T& out) -> std::from_chars_result;

  static HOSQ_ALWAYS_INLINE auto try_read_binary64(const char* first,
                                                   const char* end, double& out,
                                                   const char*& parsed_end)
      -> bool;

  template <class T, bool Floating>
  static HOSQ_ALWAYS_INLINE auto try_parse_typed_number(const char* first,
                                                        const char* end, T& out,
                                                        const char*& parsed_end)
      -> bool;

  // The adjacent scalar scan + numeric decode can use from_chars' end
  // pointer as the token boundary. No preliminary scalar-length pass is needed.
  // Resolved tokens, invalid prefixes and escapes keep the original path so
  // error details, partial writes and cached token lengths remain unchanged.
  template <class T, bool Into>
  HOSQ_ALWAYS_INLINE auto read_number_impl(const state_type& st, T& value) const
      -> bool;

 private:
  template <class T, bool Into>
  HOSQ_COLD_NOINLINE auto read_number_fallback(const state_type& st,
                                               T& value) const -> bool;

 public:
  // Sets the error flag and records err (first call wins; subsequent calls are
  // no-ops). After this, current_token() always returns a TokenType::Error
  // token.
  HOSQ_COLD_NOINLINE void report_error(const state_type& st,
                                       Error err) const noexcept;

  void clear_error(const state_type& st) const noexcept;

  [[nodiscard]] HOSQ_ALWAYS_INLINE auto current_token(
      const state_type& st) const noexcept -> const Token&;

  // Mutable overload used by ext::ScanScalar specializations to cache resolved
  // lengths directly into the token.
  [[nodiscard]] HOSQ_ALWAYS_INLINE auto current_token(
      state_type& st) const noexcept -> Token&;

  [[nodiscard]] HOSQ_ALWAYS_INLINE auto error(
      const state_type& st) const noexcept -> Error;

  [[nodiscard]] HOSQ_ALWAYS_INLINE auto input(
      const state_type& st) const noexcept -> BytesView;

  // Scan full bounded blocks; escape handling and the short tail stay scalar.
  // No padding, prepass, allocation or decoded-string buffer is required.
  static HOSQ_ALWAYS_INLINE auto string_end(const char* p,
                                            const char* end) noexcept -> const
      char*;

  // Advances st.pos past the current scalar token and caches its length.
  // Called by the state machine when a Scalar was never scanned by an ext::
  // step.
  HOSQ_ALWAYS_INLINE auto resolve_skip(state_type& st) const noexcept -> bool;

 private:
  static constexpr auto kStrCtx =
      static_cast<std::uint8_t>(JsonTokenContext::string);
  static constexpr auto kLitCtx =
      static_cast<std::uint8_t>(JsonTokenContext::literal);
  static constexpr auto kNoneCtx =
      static_cast<std::uint8_t>(JsonTokenContext::none);

  static auto plain_key_end(const char* first, const char* end) noexcept -> const
      char*;

  HOSQ_ALWAYS_INLINE auto try_skip_scalar_member(state_type& st,
                                                 const char* p) const noexcept
      -> bool;

  static HOSQ_ALWAYS_INLINE auto is_ws(char c) noexcept -> bool;

  static HOSQ_ALWAYS_INLINE auto skip_ws_generic(const char*& p,
                                                 const char* end) noexcept
      -> bool;

#if defined(__GNUC__) || defined(__clang__)
  __attribute__((noinline))
#elif defined(_MSC_VER)
  __declspec(noinline)
#endif
  static auto skip_ws_pretty_slow(const char*& p, const char* end) noexcept
      -> bool;

  static HOSQ_ALWAYS_INLINE auto skip_ws_pretty(const char*& p,
                                                const char* end) noexcept
      -> bool;

 public:
  static HOSQ_ALWAYS_INLINE auto skip_whitespace(const char*& p,
                                                 const char* end) noexcept
      -> bool;

 private:
  static HOSQ_ALWAYS_INLINE auto off(const state_type& st,
                                     const char* p) noexcept -> std::size_t;

  static HOSQ_ALWAYS_INLINE auto is_num_start(char c) noexcept -> bool;

  static HOSQ_ALWAYS_INLINE auto make_tok(std::size_t o, std::size_t len,
                                          TokenType type,
                                          std::uint8_t ctx) noexcept -> Token;

  static HOSQ_ALWAYS_INLINE auto lazy_scalar(std::size_t content_off,
                                             std::uint8_t ctx) noexcept -> Token;

  HOSQ_ALWAYS_INLINE auto push_ctx(state_type& st, std::uint8_t kind,
                                   std::size_t err_off) const noexcept -> bool;

  HOSQ_ALWAYS_INLINE auto pop_ctx(state_type& st) const noexcept -> void;

  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto in_object(const state_type& st) const noexcept -> bool;

  auto read_one(state_type& st, Token& out) const noexcept -> bool;

  template <JsonTokenContext Kind = JsonTokenContext::none>
  HOSQ_ALWAYS_INLINE auto read_value(state_type& st, Token& out) const noexcept
      -> bool;

  template <JsonTokenContext Kind = JsonTokenContext::none>
  HOSQ_ALWAYS_INLINE auto read_value_or_array_end(state_type& st,
                                                  Token& out) const noexcept
      -> bool;

  HOSQ_ALWAYS_INLINE auto read_key(state_type& st, bool allow_end,
                                   Token& out) const noexcept -> bool;

  // After a key string token: skip it if unresolved, find ':', then read value.
  template <JsonTokenContext Kind = JsonTokenContext::none>
  HOSQ_ALWAYS_INLINE auto read_colon_then_value(state_type& st,
                                                Token& out) const noexcept
      -> bool;

  // After a value token: skip it if unresolved, then find ',' or '}' or ']'.
  template <JsonTokenContext Kind = JsonTokenContext::none>
  HOSQ_ALWAYS_INLINE auto read_comma_or_close(state_type& st,
                                              Token& out) const noexcept -> bool;
};

// The default JSON reader shares the existing pipeline specializations.
template <std::size_t MaxDepth = 128, InputPadding Padding = InputPadding::none,
          WhitespaceMode Mode = WhitespaceMode::Auto,
          FrameStorage StorageMode = FrameStorage::dynamic>
using Reader = FastReader<MaxDepth, Padding, Mode, StorageMode>;

template <std::size_t MaxDepth, InputPadding Padding = InputPadding::none,
          WhitespaceMode Mode = WhitespaceMode::Auto>
using ZeroAllocReader = Reader<MaxDepth, Padding, Mode, FrameStorage::fixed>;

}  // namespace json

template <std::size_t MaxDepth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct ReaderTraits<json::FastReader<MaxDepth, Padding, Mode, StorageMode>> {
  using direct_collect_reader =
      json::FastReader<MaxDepth, Padding, Mode, StorageMode>;
  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

namespace detail {

// Diagnostics compare byte spans, so resolve lazy scalars on the replay cursor.
template <std::size_t MaxDepth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DiagnosticReplayReader<
    json::FastReader<MaxDepth, Padding, Mode, StorageMode>> {
  using type = json::FastReader<MaxDepth>;

  static auto next_token(type& reader, typename type::state_type& state) -> bool;
};

template <std::size_t MaxDepth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct ReaderErrorAccess<
    json::FastReader<MaxDepth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<MaxDepth, Padding, Mode, StorageMode>;

  static auto get(const Reader&, const typename Reader::state_type& state)
      -> ErrorState;

  static void report(const Reader&, const typename Reader::state_type& state,
                     ErrorInfo error);
};

}  // namespace detail

static_assert(ReaderConcept<json::FastReader<>>);

}  // namespace hosq

// ── ext specializations ──────────────────────────────────────────────────────

namespace hosq::ext {

template <std::size_t Depth, json::InputPadding Padding,
          FrameStorage StorageMode>
struct ReaderDispatch<
    json::FastReader<Depth, Padding, json::WhitespaceMode::Auto, StorageMode>> {
  template <class Function>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::FastReader<Depth, Padding, json::WhitespaceMode::Auto, StorageMode>&
          reader,
      json::JsonFastReaderState<Depth, StorageMode>& state,
      Function&& function) const -> decltype(auto);
};

template <ReaderConcept R>
struct DecodeSkipValue;

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
struct ScanScalar<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>> {
  using Reader = hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>;
  using State = typename Reader::state_type;
  using member_skip_reader = Reader;  // Opt in only the builtin adapter.

  template <StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(json::detail::MemberInput<Reader, Key>,
                                     Context&) const
      -> json::detail::MemberInput<Reader, Key, true>;

  template <class T, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(const DecodeContext<T, Reader, Phase>&)
      const -> json::detail::ScalarInput<Reader>;

  template <class T, TryPhase Phase>
  HOSQ_ALWAYS_INLINE static auto resolved(
      const DecodeContext<T, Reader, Phase>& ctx) -> ScalarView;

  HOSQ_ALWAYS_INLINE static auto resolved(const Reader& reader, const State& st)
      -> ScalarView;

 private:
  static HOSQ_ALWAYS_INLINE auto advance_resolved(const State& st,
                                                  const Token& tok) -> void;

  static HOSQ_ALWAYS_INLINE auto resolve_scalar(const Reader& reader,
                                                const State& st,
                                                const Token& tok) -> void;
};

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeSkipValue<
    hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>> {
  using Reader = hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>;
  using State = typename Reader::state_type;
  using member_skip_reader = Reader;  // Opt in only the builtin adapter.

  template <class T, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(const ScalarView&,
                                     DecodeContext<T, Reader, Phase>&) const
      -> void;

  template <class T, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(const ObjectView&,
                                     DecodeContext<T, Reader, Phase>& ctx) const
      -> void;

  template <class T, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(const ArrayView&,
                                     DecodeContext<T, Reader, Phase>& ctx) const
      -> void;

  template <class T, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(DecodeContext<T, Reader, Phase>& ctx) const
      -> void;

 private:
  static HOSQ_ALWAYS_INLINE auto skip_scalar(const Reader& reader, State& st,
                                             const Token& tok) -> void;

#if defined(__GNUC__) || defined(__clang__)
  __attribute__((cold, noinline))
#elif defined(_MSC_VER)
  __declspec(noinline)
#endif
  static void skip_error(State& st, ErrorCode code, std::size_t offset,
                         const char* detail);

  // Return the first bracket outside a quoted string, or end. Each byte of
  // the classification word holds three independent flags. Multiplication by
  // 0x0101... sums the quote flags up to each lane; the low bits give parity.
  static HOSQ_ALWAYS_INLINE auto next_bracket(const char* p, const char* end)
      -> const char*;

  template <class T, TryPhase Phase>
  static HOSQ_ALWAYS_INLINE auto skip_container(
      DecodeContext<T, Reader, Phase>& ctx, TokenType expected_type,
      char expected_close) -> void;
};

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>> {
  using Reader = hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>;

  template <class T, TryPhase Phase>
  auto operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, DecodeContext<T, Reader, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, const DecodeContext<T, Reader, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(DecodeContext<T, Reader, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  using BoundedReader =
      hosq::json::FastReader<MaxDepth, hosq::json::InputPadding::none, Mode,
                             StorageMode>;
  static auto borrow(Dom& dom, std::span<char> input) -> bool;

 private:
  static auto capture(Reader& reader, typename Reader::state_type& st,
                      std::size_t max_depth) -> Dom;
};

}  // namespace hosq::ext

namespace hosq::json::detail {

template <class Step>
struct NumberValue {};

template <decode::detail::Number T>
struct NumberValue<decode::detail::NumberImpl<T>> {
  using type = T;
};

template <class Step, class Context, class Default, class = void>
struct AcceptedInput {
  using type = Default;
};

template <class Step, class Context, class Default>
struct AcceptedInput<Step, Context, Default,
                     std::void_t<typename Step::view_step,
                                 typename Step::template input_type<Context>>> {
  using type =
      std::conditional_t<std::same_as<typename Step::view_step, Step>,
                         typename Step::template input_type<Context>, Default>;
};

template <class Native, class Ordinary, class Accepted = Native>
struct NativeInputView {
  template <class Step, class Context>
  using type = std::conditional_t<
      ::hosq::detail::use_fast_paths &&
          std::same_as<typename AcceptedInput<Step, Context, Ordinary>::type,
                       Accepted>,
      Native, Ordinary>;

  template <class Step, class Context>
  HOSQ_ALWAYS_INLINE static auto get(Native& input, Context& ctx)
      -> type<Step, Context>;
};

}  // namespace hosq::json::detail

namespace hosq::ext {

template <class R>
struct InputView<json::detail::ScalarInput<R>>
    : json::detail::NativeInputView<json::detail::ScalarInput<R>, ScalarView> {};

template <class R>
struct InputView<json::detail::ArrayInput<R>>
    : json::detail::NativeInputView<json::detail::ArrayInput<R>, ArrayView> {};

template <class R, StringLiteral Key>
struct InputView<json::detail::MemberInput<R, Key, true>>
    : json::detail::NativeInputView<json::detail::MemberInput<R, Key, true>,
                                    ScalarView, json::detail::ScalarInput<R>> {};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeNumber<json::FastReader<Depth, Padding, Mode, StorageMode>>
    : DecodeNumberDefault<json::FastReader<Depth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ScalarInput<Reader>;
  using DecodeNumberDefault<Reader>::operator();

  template <class T, StringLiteral Key, class Context>
  HOSQ_COLD_NOINLINE auto decode_member_fallback(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> std::remove_cvref_t<T>;

  template <class T, StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> std::remove_cvref_t<T>;

  template <class T, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(const input_type&, const Context& ctx) const
      -> std::remove_cvref_t<T>;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeNumberInto<json::FastReader<Depth, Padding, Mode, StorageMode>>
    : DecodeNumberIntoDefault<
          json::FastReader<Depth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ScalarInput<Reader>;
  using DecodeNumberIntoDefault<Reader>::operator();

  template <class T, StringLiteral Key, class Context>
  HOSQ_COLD_NOINLINE auto decode_member_fallback(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> void;

  template <class T, StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> void;

  template <class T, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(const input_type&, const Context& ctx) const
      -> void;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeStringView<json::FastReader<Depth, Padding, Mode, StorageMode>>
    : DecodeStringViewDefault<
          json::FastReader<Depth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ScalarInput<Reader>;
  using DecodeStringViewDefault<Reader>::operator();

  template <StringLiteral Key, class Context>
  [[nodiscard]] HOSQ_COLD_NOINLINE auto decode_member_fallback(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> std::string_view;

  template <StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> std::string_view;

  template <class Storage, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(
      const input_type&, const DecodeContext<Storage, Reader, Phase>& ctx) const
      -> std::string_view;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeBoolean<json::FastReader<Depth, Padding, Mode, StorageMode>>
    : DecodeBooleanDefault<json::FastReader<Depth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ScalarInput<Reader>;
  using DecodeBooleanDefault<Reader>::operator();

  template <StringLiteral Key, class Context>
  HOSQ_COLD_NOINLINE auto decode_member_fallback(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> bool;

  template <StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
      -> bool;

  template <class Storage, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(
      const input_type&, DecodeContext<Storage, Reader, Phase>& ctx) const
      -> bool;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct ScanArray<json::FastReader<Depth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;

  template <class Storage, TryPhase Phase>
  HOSQ_ALWAYS_INLINE static auto resolved(
      const DecodeContext<Storage, Reader, Phase>& ctx) -> ArrayView;

  template <class Storage, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(DecodeContext<Storage, Reader, Phase>& ctx)
      const -> json::detail::ArrayInput<Reader>;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode, auto Scan,
          auto Number, std::size_t N>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           requires {
             typename json::detail::NumberValue<
                 std::remove_cvref_t<decltype(Number)>>::type;
           })
struct DecodeCollect<json::FastReader<Depth, Padding, Mode, StorageMode>,
                     Pipeline<Scan, Number>, N>
    : DecodeCollectDefault<json::FastReader<Depth, Padding, Mode, StorageMode>,
                           Pipeline<Scan, Number>, N> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ArrayInput<Reader>;
  using Base = DecodeCollectDefault<Reader, Pipeline<Scan, Number>, N>;
  using Base::operator();

  template <class Storage, TryPhase Phase>
  HOSQ_COLD_NOINLINE auto decode_array_fallback(
      DecodeContext<Storage, Reader, Phase>& ctx) const
      -> std::array<typename Base::terminal_type, N>;

  template <class Storage, TryPhase Phase>
  HOSQ_ALWAYS_INLINE auto operator()(
      const input_type&, DecodeContext<Storage, Reader, Phase>& ctx) const
      -> std::array<typename Base::terminal_type, N>;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>> {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;

  template <auto First, auto... Rest>
  static consteval auto accepts(Pipeline<First, Rest...>*) -> bool;

  // YAML unescaping is an identity on JSON input.
  template <class Pipe>
  using IsOwnedJsonStringPipeline =
      hosq::detail::IsOwnedTypedStringPipeline<Pipe, true>;

  template <StringLiteral Key, TryPhase Phase, class Value>
  static consteval auto supports_scalar_fast_path() -> bool;

  template <class Value>
  static HOSQ_ALWAYS_INLINE auto try_read_owned_string(Value& value,
                                                       const char* first,
                                                       const char* end) -> const
      char*;

  template <class Value>
  static auto read_owned_escaped_string(Value& value, const char* first,
                                        const char* special, const char* end)
      -> const char*;

  template <StringLiteral Key, TryPhase Phase, class Value>
  static HOSQ_COLD_NOINLINE auto decode_owned_string_fallback(
      Value& value, Reader& reader, typename Reader::state_type& state) -> void;

  template <StringLiteral Key, TryPhase Phase, class Value, class Prepare>
  static HOSQ_ALWAYS_INLINE auto decode_scalar(
      Value& value, Reader& reader, typename Reader::state_type& state,
      Prepare prepare) -> bool;

  template <StringLiteral Key, class Value>
  HOSQ_ALWAYS_INLINE auto decode(Value& value, Reader& reader,
                                 typename Reader::state_type& state) const
      -> bool;

  static HOSQ_COLD_NOINLINE auto prepare_matched_member_slow(
      Reader& reader, typename Reader::state_type& state, const char* first,
      std::size_t key_len) -> bool;

  template <StringLiteral Key, class Value>
  static HOSQ_COLD_NOINLINE auto decode_matched_member_fallback(
      Value& value, Reader& reader, typename Reader::state_type& state,
      const char* first) -> bool;

  template <bool Matched, int CommaHint = -1, class Item>
  static HOSQ_ALWAYS_INLINE auto decode_projected_member(
      Item& item, Reader& reader, typename Reader::state_type& state,
      const char* first = nullptr) -> bool;

  template <class Store>
  struct IsSimpleStore : std::false_type {};

  template <>
  struct IsSimpleStore<store::detail::AssignImpl> : std::true_type {};

  template <>
  struct IsSimpleStore<store::detail::OnceImpl> : std::true_type {};

  template <class Pipe>
  struct LocalValueTraits {
    static constexpr int kind = 0;
  };

  template <auto Scan, auto Dec, auto Store>
    requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                          scan::detail::ScanScalar> &&
             std::same_as<std::remove_cvref_t<decltype(Dec)>,
                          decode::detail::StringViewImpl> &&
             IsSimpleStore<std::remove_cvref_t<decltype(Store)>>::value)
  struct LocalValueTraits<Pipeline<Scan, Dec, Store>> {
    static constexpr int kind = 1;  // string_view
  };

  template <auto Scan, auto Dec, auto Store>
    requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                          scan::detail::ScanScalar> &&
             requires {
               typename json::detail::NumberValue<
                   std::remove_cvref_t<decltype(Dec)>>::type;
             } && IsSimpleStore<std::remove_cvref_t<decltype(Store)>>::value)
  struct LocalValueTraits<Pipeline<Scan, Dec, Store>> {
    static constexpr int kind = 2;  // decode::number<T>
    using value_type = typename json::detail::NumberValue<
        std::remove_cvref_t<decltype(Dec)>>::type;
  };

  template <auto Scan, auto Dec, auto Store>
    requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                          scan::detail::ScanScalar> &&
             std::same_as<std::remove_cvref_t<decltype(Dec)>,
                          decode::detail::BooleanImpl> &&
             IsSimpleStore<std::remove_cvref_t<decltype(Store)>>::value)
  struct LocalValueTraits<Pipeline<Scan, Dec, Store>> {
    static constexpr int kind = 3;  // decode::boolean
  };

  template <class Pipe>
    requires hosq::detail::TypedNumScalarPipeInfo<Pipe, true>::value
  struct LocalValueTraits<Pipe>
      : hosq::detail::TypedNumScalarPipeInfo<Pipe, true> {
    using value_type =
        typename hosq::detail::TypedNumScalarPipeInfo<Pipe, true>::elem_type;
    static constexpr int kind = 4;
  };

  template <auto Scan, auto Dec, auto Store>
    requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                          scan::detail::ScanScalar> &&
             std::same_as<std::remove_cvref_t<decltype(Dec)>,
                          decode::detail::ScalarCodecImpl<bool>> &&
             IsSimpleStore<std::remove_cvref_t<decltype(Store)>>::value)
  struct LocalValueTraits<Pipeline<Scan, Dec, Store>> {
    static constexpr int kind = 5;  // types::Bool
  };

  template <class Pipe>
  struct NumScalarPipeInfo {
    static constexpr bool value = false;
  };

  template <auto Scan, auto Num>
    requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                          scan::detail::ScanScalar> &&
             requires {
               typename json::detail::NumberValue<
                   std::remove_cvref_t<decltype(Num)>>::type;
             })
  struct NumScalarPipeInfo<Pipeline<Scan, Num>> {
    static constexpr bool value = true;
    using elem_type = typename json::detail::NumberValue<
        std::remove_cvref_t<decltype(Num)>>::type;
  };

  template <class Step>
  struct FixedNumCollectInfo {
    static constexpr bool value = false;
  };

  template <auto InnerPipe, auto N>
    requires(
        NumScalarPipeInfo<std::remove_cvref_t<decltype(InnerPipe)>>::value &&
        std::integral<decltype(N)> && !std::same_as<decltype(N), bool> && N >= 0)
  struct FixedNumCollectInfo<decode::detail::CollectImpl<InnerPipe, N>> {
    static constexpr bool value = true;
    using elem_type = typename NumScalarPipeInfo<
        std::remove_cvref_t<decltype(InnerPipe)>>::elem_type;
    static constexpr std::size_t size = static_cast<std::size_t>(N);
  };

  template <auto Scan, auto Collect, auto Store>
    requires(
        std::same_as<std::remove_cvref_t<decltype(Scan)>,
                     scan::detail::ScanArray> &&
        FixedNumCollectInfo<std::remove_cvref_t<decltype(Collect)>>::value &&
        IsSimpleStore<std::remove_cvref_t<decltype(Store)>>::value)
  struct LocalValueTraits<Pipeline<Scan, Collect, Store>> {
    static constexpr int kind = 6;  // fixed numeric std::array<T, N>
    using elem_type = typename FixedNumCollectInfo<
        std::remove_cvref_t<decltype(Collect)>>::elem_type;
    static constexpr std::size_t size =
        FixedNumCollectInfo<std::remove_cvref_t<decltype(Collect)>>::size;
  };

  template <auto Scan, auto Dec, auto Store>
    requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                          scan::detail::ScanScalar> &&
             std::same_as<std::remove_cvref_t<decltype(Dec)>,
                          decode::detail::ScalarCodecImpl<std::nullptr_t>> &&
             IsSimpleStore<std::remove_cvref_t<decltype(Store)>>::value)
  struct LocalValueTraits<Pipeline<Scan, Dec, Store>> {
    static constexpr int kind = 7;  // types::Null
  };

  template <class Pipe>
    requires hosq::detail::TypedNumArrayPipelineInfo<Pipe>::value
  struct LocalValueTraits<Pipe> : hosq::detail::TypedNumArrayPipelineInfo<Pipe> {
    static constexpr int kind = 8;
  };

  template <class Value>
  static consteval auto is_local_value_pipeline() -> bool;

  template <class Value>
  static HOSQ_ALWAYS_INLINE auto try_decode_local_value(Value& value,
                                                        const char*& p,
                                                        const char* end,
                                                        bool can_nest) -> bool;

  template <class Item>
  static HOSQ_COLD_NOINLINE auto decode_projected_member_cold(
      Item& item, Reader& reader, typename Reader::state_type& state,
      const char* first) -> bool;

  struct ProjectionCursor {
    const char* p{};
    const char* end{};
    bool has_comma{};
    bool dirty{};
    bool can_nest{};
    const char* key{};
    bool consumed{};
    const char* last_val_start{nullptr};
    std::uint8_t last_val_kind{0};  // 0=scalar lit, 1=scalar str, 2=array end

    HOSQ_ALWAYS_INLINE auto record_local_value(const char* val_start,
                                               const char* val_end) -> void;

    HOSQ_ALWAYS_INLINE auto sync_state(Reader& reader,
                                       typename Reader::state_type& state)
        -> void;

    HOSQ_ALWAYS_INLINE auto reload_state(
        const typename Reader::state_type& state) -> void;
  };

  struct ProjectionNoCommit {
    HOSQ_ALWAYS_INLINE auto operator()(std::size_t) const noexcept -> void;
  };

  // Keep each ordered-prefix step and matched-key handler dependent only on
  // its own Entry type so wide schemas do not embed the full Entries... pack
  // inside every handler's mangled type or debug info.
  template <std::size_t Idx, class Item>
  static HOSQ_ALWAYS_INLINE auto decode_ordered_prefix_item(
      Item& item, Reader& reader, typename Reader::state_type& state,
      ProjectionCursor& cur) -> bool;

  template <class Item>
  static HOSQ_ALWAYS_INLINE auto make_projection_handler(
      Item& item, Reader& reader, typename Reader::state_type& state,
      ProjectionCursor& cur) {
    using Entry = std::remove_cvref_t<Item>;
    constexpr auto Key = Entry::key_literal;
    return meta::make_handler<Key>([&item, &reader, &state,
                                    &cur]() HOSQ_ALWAYS_INLINE_ATTR -> void {
      using Value = typename Entry::value_type;
      using Ctx =
          DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
      if constexpr (std::is_void_v<
                        decltype(::hosq::detail::EntryAccess::value_elem(item)
                                     .decode(std::declval<Ctx&>()))> &&
                    is_local_value_pipeline<Value>()) {
        const char* vp = cur.key + Entry::key_literal.size() + 1;
        bool ready = false;
        if constexpr (Mode == json::WhitespaceMode::Compact) {
          if (cur.end - vp >= 2 && *vp == ':' && !Reader::is_ws(vp[1]))
              [[likely]] {
            ++vp;
            ready = true;
          }
        }
        if (!ready) {
          if (Reader::skip_whitespace(vp, cur.end) && *vp == ':') {
            ++vp;
            ready = Reader::skip_whitespace(vp, cur.end);
          }
        }
        const char* const val_start = vp;
        if (ready &&
            try_decode_local_value(::hosq::detail::EntryAccess::value_elem(item),
                                   vp, cur.end, cur.can_nest)) [[likely]] {
          cur.record_local_value(val_start, vp);
          cur.consumed = true;
          return;
        }
        cur.sync_state(reader, state);
        cur.consumed =
            decode_projected_member_cold(item, reader, state, cur.key);
        cur.reload_state(state);
        return;
      }
      cur.sync_state(reader, state);
      cur.consumed = decode_projected_member<true>(item, reader, state, cur.key);
      cur.reload_state(state);
    });
  }

  static HOSQ_ALWAYS_INLINE auto next_projection_key(const ProjectionCursor& cur)
      -> const char*;

  template <bool SkipUnknown = true, class... Entries>
  auto decode_projection_members(
      std::tuple<Entries&...>& entries, Reader& reader,
      typename Reader::state_type& state,
      ::hosq::detail::MemberBits<sizeof...(Entries)>& seen) const -> bool;

  template <class... Entries, class Fallback>
  static HOSQ_COLD_NOINLINE auto resume_ordered_entries_cold(
      std::tuple<Entries&...>& entries, std::size_t done, Fallback& fallback)
      -> void;

  template <class... Entries, class Fallback>
    requires((hosq::detail::ConstKeyEntryT<std::remove_cvref_t<Entries>> &&
              ...) &&
             (json::detail::plain_member_key(
                  std::remove_cvref_t<Entries>::key_literal.view()) &&
              ...))
  HOSQ_ALWAYS_INLINE auto decode_ordered_entries(
      std::tuple<Entries&...>& entries, Reader& reader,
      typename Reader::state_type& state, Fallback fallback) const -> bool;

  template <class T>
  auto try_decode_document(Reader&, typename Reader::state_type&,
                           std::string_view in, T& out) const -> bool;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>
    : json::detail::SemanticScalarCodec {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ScalarInput<Reader>;
  using json::detail::SemanticScalarCodec::operator();

  template <class E, class Result>
  static HOSQ_ALWAYS_INLINE auto try_read_typed_array(
      Reader&, typename Reader::state_type& st, Result& out) -> bool;

  template <class K, class V, class Result, class KeyIndex>
  static HOSQ_ALWAYS_INLINE auto try_read_typed_mapping(
      Reader&, typename Reader::state_type& st, Result& out, KeyIndex& key_index)
      -> bool;

  template <class T, bool Floating, StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto decode_typed_number(
      json::detail::MemberInput<Reader, Key, true> input, const Context& ctx,
      T& out) const -> bool;

  template <class T, bool Floating, class Context>
  HOSQ_ALWAYS_INLINE auto decode_typed_number(const input_type&,
                                              const Context& ctx, T& out) const
      -> bool;

  using json::detail::SemanticScalarCodec::decode_typed_number;

  template <StringLiteral Key, class Context, class T>
  HOSQ_COLD_NOINLINE auto decode_member_fallback(
      json::detail::MemberInput<Reader, Key, true> input, const Context& ctx,
      T& output) const -> bool;

  template <StringLiteral Key, class Context, class T>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::detail::MemberInput<Reader, Key, true> input, const Context& ctx,
      T& output) const -> bool;

  template <class Context, class T>
  HOSQ_ALWAYS_INLINE auto operator()(const input_type&, const Context& ctx,
                                     T& output) const -> bool;

  template <class Context>
  auto operator()(const ScalarView& view, const Context& ctx,
                  SemanticNumber& output) const -> bool;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct DecodeStringSource<json::FastReader<Depth, Padding, Mode, StorageMode>>
    : json::detail::StringSourceCodec {
  using Reader = json::FastReader<Depth, Padding, Mode, StorageMode>;
  using input_type = json::detail::ScalarInput<Reader>;
  using json::detail::StringSourceCodec::operator();

  template <StringLiteral Key, class Context>
  HOSQ_COLD_NOINLINE auto decode_member_fallback(
      json::detail::MemberInput<Reader, Key, true> input, const Context& ctx,
      std::string_view& output) const -> bool;

  template <StringLiteral Key, class Context>
  HOSQ_ALWAYS_INLINE auto operator()(
      json::detail::MemberInput<Reader, Key, true> input, const Context& ctx,
      std::string_view& output) const -> bool;

  template <class Context>
  HOSQ_ALWAYS_INLINE auto operator()(const input_type&, const Context& ctx,
                                     std::string_view& output) const -> bool;
};

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
struct UnescapeString<json::FastReader<Depth, Padding, Mode, StorageMode>,
                      Format::json> : json::detail::UnescapeStringCodec {};

}  // namespace hosq::ext

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::json::detail {

// EntryInput only constructs this tag after proving the scalar member prefix.
// The key and scan phase are compile-time facts; there is no runtime payload.
template <class Reader, StringLiteral Key, bool Scanned>
struct MemberInput {
 private:
  constexpr MemberInput() = default;
  friend struct hosq::ext::EntryInput<Reader>;
  friend struct hosq::ext::ScanScalar<Reader>;

 public:
  template <class Context>
  [[nodiscard]] HOSQ_ALWAYS_INLINE auto state(Context& ctx) const ->
      typename Reader::state_type& {
    // Only EntryInput and ScanScalar can create this pending-member tag. Its
    // internal caller contract pairs it with the mutable state owned by
    // EntryInput, even when const tail dispatch presents a const context view.
    return const_cast<typename Reader::state_type&>(ctx.reader_state());
  }
  template <class Context>
  auto materialize(Context& ctx) const -> hosq::ScalarView;
};

template <class Reader>
struct ScalarInput {
  template <class Context>
  static auto materialize(Context& ctx) -> hosq::ScalarView;
};

template <class Reader>
struct ArrayInput {
  template <class Context>
  static auto materialize(Context& ctx) -> hosq::ArrayView;
};

// Bit 0: JSON whitespace. Bit 1: an unquoted scalar terminator.
// Preserve the existing structural-skip contract, including control bytes.
inline constexpr auto fast_byte_classes = []() -> auto {
  std::array<unsigned char, 256> flags{};
  flags[9] = flags[10] = flags[13] = flags[32] = 1;
  for (int i = 0; i <= 32; ++i) flags[i] |= 2;
  for (int i : {44, 125, 93, 58}) flags[i] |= 2;
  return flags;
}();

template <class Reader, StringLiteral Key, bool Scanned>
template <class Context>
[[nodiscard]] HOSQ_ALWAYS_INLINE auto
MemberInput<Reader, Key, Scanned>::materialize(Context& ctx) const
    -> hosq::ScalarView {
  ctx.reader().materialize_scalar_member(this->state(ctx));
  return ext::ScanScalar<Reader>::resolved(ctx);
}

template <class Reader>
template <class Context>
HOSQ_ALWAYS_INLINE auto ScalarInput<Reader>::materialize(Context& ctx)
    -> hosq::ScalarView {
  return ext::ScanScalar<Reader>::resolved(ctx);
}

template <class Reader>
template <class Context>
HOSQ_ALWAYS_INLINE auto ArrayInput<Reader>::materialize(Context& ctx)
    -> hosq::ArrayView {
  return ext::ScanArray<Reader>::resolved(ctx);
}

constexpr auto plain_member_key(std::string_view key) -> bool {
  for (unsigned char c : key)
    if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') return false;
  return true;
}

}  // namespace hosq::json::detail

namespace hosq::json {

template <std::size_t MaxDepth, FrameStorage StorageMode>
inline auto JsonFastReaderState<MaxDepth, StorageMode>::checkpoint()
    const noexcept -> JsonFastReaderCheckpoint<MaxDepth, StorageMode> {
  JsonFastReaderCheckpoint<MaxDepth, StorageMode> saved{pos, ctx_size, expect};
  if constexpr (StorageMode == FrameStorage::fixed) {
    std::copy_n(ctx_stack.begin(), ctx_size, saved.snapshot.frames.begin());
    saved.snapshot.token = current;
  }
  return saved;
}

template <std::size_t MaxDepth, FrameStorage StorageMode>
inline auto JsonFastReaderState<MaxDepth, StorageMode>::rollback(
    const JsonFastReaderCheckpoint<MaxDepth, StorageMode>& cp) noexcept -> void {
  pos = cp.pos;
  ctx_size = cp.ctx_size;
  expect = cp.expect;
  if constexpr (StorageMode == FrameStorage::fixed) {
    std::copy_n(cp.snapshot.frames.begin(), ctx_size, ctx_stack.begin());
    current = cp.snapshot.token;
  }
  // Dynamic mode intentionally keeps cached token lengths across checkpoint
  // rollback.
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class Function>
  requires(Mode == WhitespaceMode::Auto)
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::with_reader(
    state_type& state, Function&& function) const -> decltype(auto) {
  const char* p = state.begin;
  const char* end = state.end;
  while (p != end && is_ws(*p)) ++p;
  const bool pretty = p != end && end - p >= 3 && (*p == '{' || *p == '[') &&
                      is_ws(p[1]) && is_ws(p[2]);
  if (pretty) {
    FastReader<MaxDepth, Padding, WhitespaceMode::Pretty, StorageMode> reader;
    return std::forward<Function>(function)(&reader);
  }
  FastReader<MaxDepth, Padding, WhitespaceMode::Compact, StorageMode> reader;
  return std::forward<Function>(function)(&reader);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto FastReader<MaxDepth, Padding, Mode, StorageMode>::reset(
    state_type& st, input_type input) const noexcept -> void {
  st.begin = input.data();
  st.pos = input.data();
  st.end = input.data() + input.size();
  st.input_view = input;
  st.ctx_size = 0;
  st.expect = JsonFastExpect::value;
  st.last_error = hosq::detail::ErrorInfo::ok();
  st.error_flag = false;
  st.current = {
      .offset = 0,
      .length = 0,
      .type = TokenType::End,
      .context = static_cast<std::uint8_t>(JsonTokenContext::none),
  };
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::next_token_impl(
    state_type& st) const noexcept -> bool {
  if (st.error_flag) [[unlikely]]
    return false;
  Token tok{};
  if (!read_one(st, tok)) [[unlikely]] {
    return false;
  }
  st.current = tok;
  clear_success_error(st);
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <Expect E, JsonTokenContext Kind>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::next_token_impl(
    state_type& st) const noexcept -> bool {
  if (st.error_flag) [[unlikely]]
    return false;
  Token tok{};
  bool ok{};
  if constexpr (E == Expect::value) {
    ok = st.expect == JsonFastExpect::value ? read_value<Kind>(st, tok)
                                            : read_one(st, tok);
  } else if constexpr (E == Expect::member_value) {
    ok = st.expect == JsonFastExpect::colon_delimiter
             ? read_colon_then_value<Kind>(st, tok)
             : read_one(st, tok);
  } else if constexpr (E == Expect::next_member_or_end) {
    if (st.expect == JsonFastExpect::key_or_end)
      ok = read_key(st, true, tok);
    else if (st.expect == JsonFastExpect::comma_delimiter)
      ok = read_comma_or_close<Kind>(st, tok);
    else
      ok = read_one(st, tok);
  } else if constexpr (E == Expect::next_element_or_end) {
    if (st.expect == JsonFastExpect::value_or_end)
      ok = read_value_or_array_end<Kind>(st, tok);
    else if (st.expect == JsonFastExpect::comma_delimiter)
      ok = read_comma_or_close<Kind>(st, tok);
    else
      ok = read_one(st, tok);
  } else {
    ok = st.expect == JsonFastExpect::comma_delimiter
             ? read_comma_or_close<Kind>(st, tok)
             : read_one(st, tok);
  }
  if (!ok) [[unlikely]]
    return false;
  st.current = tok;
  clear_success_error(st);
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <ReadPosition Position>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::next_token_impl(
    state_type& st) const noexcept -> bool {
  if (st.error_flag) [[unlikely]]
    return false;
  Token tok{};
  bool ok{};
  if constexpr (Position == ReadPosition::value)
    ok = read_value(st, tok);
  else
    ok = read_colon_then_value(st, tok);
  if (!ok) [[unlikely]]
    return false;
  st.current = tok;
  clear_success_error(st);
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE void
FastReader<MaxDepth, Padding, Mode, StorageMode>::clear_success_error(
    state_type& st) noexcept {
  const auto canonical = hosq::detail::ErrorInfo::ok();
  if (st.last_error.code == canonical.code) [[likely]] {
    return;
  }
  st.last_error = canonical;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <StringLiteral Key, int CommaHint>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::const_member_start(
    const state_type& st, const char** key_end) const -> const char* {
  if constexpr (!detail::plain_member_key(Key.view())) return nullptr;
  if (st.error_flag || !in_object(st)) return nullptr;
  const char* p = st.pos;
  bool comma{};
  if constexpr (CommaHint == 1) {
    if (st.expect != JsonFastExpect::comma_delimiter ||
        st.current.length == unresolved_length)
      return nullptr;
    comma = true;
  } else if constexpr (CommaHint == 0) {
    if (st.expect != JsonFastExpect::key_or_end) return nullptr;
    comma = false;
  } else {
    comma = st.expect == JsonFastExpect::comma_delimiter;
    if (comma) {
      if (st.current.length == unresolved_length) return nullptr;
    } else if (st.expect != JsonFastExpect::key_or_end)
      return nullptr;
  }
  static constexpr auto punctuated = []() -> auto {
    std::array<char, Key.size() + 4> result{};
    result[0] = ',';
    result[1] = '"';
    for (std::size_t i = 0; i < Key.size(); ++i) result[i + 2] = Key.value[i];
    result[Key.size() + 2] = '"';
    result.back() = ':';
    return result;
  }();
  if constexpr (Mode != WhitespaceMode::Pretty) {
    if constexpr (CommaHint == 1) {
      if (std::size_t(st.end - p) >= punctuated.size() &&
          std::memcmp(p, punctuated.data(), punctuated.size()) == 0) {
        p += punctuated.size();
        if (key_end) *key_end = p - 1;
        if (!skip_whitespace(p, st.end)) return nullptr;
        return p;
      }
      if constexpr (Mode == WhitespaceMode::Compact) {
        if (st.end - p >= 2 && p[0] == ',' && p[1] == '"' &&
            (Key.size() == 0 || (st.end - p >= 3 && p[2] != Key.value[0])))
          return nullptr;
      }
    } else if constexpr (CommaHint == 0) {
      if (std::size_t(st.end - p) >= punctuated.size() - 1 &&
          std::memcmp(p, punctuated.data() + 1, punctuated.size() - 1) == 0) {
        p += punctuated.size() - 1;
        if (key_end) *key_end = p - 1;
        if (!skip_whitespace(p, st.end)) return nullptr;
        return p;
      }
      if constexpr (Mode == WhitespaceMode::Compact) {
        if (st.end - p >= 2 && p[0] == '"' &&
            (Key.size() == 0 || p[1] != Key.value[0]))
          return nullptr;
      }
    } else {
      const auto prefix_size = punctuated.size() - (comma ? 0 : 1);
      if (std::size_t(st.end - p) >= prefix_size &&
          (comma ? std::memcmp(p, punctuated.data(), punctuated.size()) == 0
                 : std::memcmp(p, punctuated.data() + 1,
                               punctuated.size() - 1) == 0)) {
        p += prefix_size;
        if (key_end) *key_end = p - 1;
        if (!skip_whitespace(p, st.end)) return nullptr;
        return p;
      }
    }
  }
  if (comma) {
    if (!skip_whitespace(p, st.end) || *p != ',') return nullptr;
    ++p;
  }
  if (!skip_whitespace(p, st.end)) return nullptr;
  constexpr auto quoted_size = Key.size() + 2;
  if (std::size_t(st.end - p) < quoted_size ||
      std::memcmp(p, punctuated.data() + 1, quoted_size) != 0)
    return nullptr;
  p += quoted_size;
  if (key_end) *key_end = p;
  if (!skip_whitespace(p, st.end) || *p != ':') return nullptr;
  ++p;
  if (!skip_whitespace(p, st.end)) return nullptr;
  return p;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
consteval auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::builtin_member_skip() -> bool {
  if constexpr (requires {
                  typename ext::ScanScalar<FastReader>::member_skip_reader;
                  typename ext::DecodeSkipValue<FastReader>::member_skip_reader;
                }) {
    return std::same_as<typename ext::ScanScalar<FastReader>::member_skip_reader,
                        FastReader> &&
           std::same_as<
               typename ext::DecodeSkipValue<FastReader>::member_skip_reader,
               FastReader>;
  }
  return false;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::select_projection_key(
    state_type& st, const char* first, std::size_t length) const -> void {
  st.current = make_tok(off(st, first), length, TokenType::Scalar, kStrCtx);
  st.pos = first + length + 1;
  st.expect = JsonFastExpect::colon_delimiter;
  clear_success_error(st);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <StringLiteral Key, int CommaHint>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_read_const_member(
    state_type& st) const -> bool {
  const char* p = const_member_start<Key, CommaHint>(st);
  if (!p) return false;
  const char c = *p;
  if (c == '{' || c == '[') {
    if (st.ctx_size == MaxDepth) return false;
    st.ctx_stack[st.ctx_size++] = c == '{' ? 1 : 0;
    st.pos = p + 1;
    st.current = make_tok(
        off(st, p), 1, c == '{' ? TokenType::ObjectBegin : TokenType::ArrayBegin,
        kNoneCtx);
    st.expect =
        c == '{' ? JsonFastExpect::key_or_end : JsonFastExpect::value_or_end;
  } else {
    if (c != '"' && !is_num_start(c) && c != 't' && c != 'f' && c != 'n')
      return false;
    const bool string = c == '"';
    st.pos = p + (string ? 1 : 0);
    st.current = lazy_scalar(off(st, st.pos), string ? kStrCtx : kLitCtx);
    st.expect = JsonFastExpect::comma_delimiter;
  }
  clear_success_error(st);
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <StringLiteral Key, bool Projected, int CommaHint>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::begin_const_scalar_member(
    state_type& st) const -> bool {
  const char* key_end{};
  const char* p =
      const_member_start<Key, CommaHint>(st, Projected ? &key_end : nullptr);
  if (!p ||
      (*p != '"' && !is_num_start(*p) && *p != 't' && *p != 'f' && *p != 'n'))
    return false;
  if constexpr (Projected) {
    // Match the key state exposed to the ordinary matched-member pipeline.
    select_projection_key(st, key_end - 1 - Key.size(), Key.size());
  }
  st.pos = p;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::begin_projection_scalar_member(
    state_type& st, const char* p) const -> bool {
  if constexpr (Mode == WhitespaceMode::Compact) {
    if (st.end - p >= 2 && *p == ':') {
      const char c = p[1];
      if (c == '"' || is_num_start(c) || c == 't' || c == 'f' || c == 'n') {
        st.pos = p + 1;
        return true;
      }
    }
  }
  if (!skip_whitespace(p, st.end) || *p != ':') return false;
  ++p;
  if (!skip_whitespace(p, st.end)) return false;
  if (*p != '"' && !is_num_start(*p) && *p != 't' && *p != 'f' && *p != 'n')
    return false;
  st.pos = p;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto FastReader<MaxDepth, Padding, Mode, StorageMode>::
    begin_projection_container_member(state_type& st, const char* p) const
    -> bool {
  if constexpr (Mode == WhitespaceMode::Compact) {
    if (st.end - p >= 2 && *p == ':') {
      const char c = p[1];
      if (c == '{' || c == '[') {
        if (st.ctx_size == MaxDepth) return false;
        st.ctx_stack[st.ctx_size++] = c == '{' ? 1 : 0;
        st.pos = p + 2;
        st.current = make_tok(
            off(st, p + 1), 1,
            c == '{' ? TokenType::ObjectBegin : TokenType::ArrayBegin, kNoneCtx);
        st.expect =
            c == '{' ? JsonFastExpect::key_or_end : JsonFastExpect::value_or_end;
        return true;
      }
    }
  }
  if (!skip_whitespace(p, st.end) || *p != ':') return false;
  ++p;
  if (!skip_whitespace(p, st.end)) return false;
  const char c = *p;
  if (c == '{' || c == '[') {
    if (st.ctx_size == MaxDepth) return false;
    st.ctx_stack[st.ctx_size++] = c == '{' ? 1 : 0;
    st.pos = p + 1;
    st.current = make_tok(
        off(st, p), 1, c == '{' ? TokenType::ObjectBegin : TokenType::ArrayBegin,
        kNoneCtx);
    st.expect =
        c == '{' ? JsonFastExpect::key_or_end : JsonFastExpect::value_or_end;
    return true;
  }
  return false;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE void
FastReader<MaxDepth, Padding, Mode, StorageMode>::materialize_scalar_member(
    state_type& st) const {
  const bool string = *st.pos == '"';
  st.pos += string ? 1 : 0;
  st.current = lazy_scalar(off(st, st.pos), string ? kStrCtx : kLitCtx);
  st.expect = JsonFastExpect::comma_delimiter;
  clear_success_error(st);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_read_member_string_view(
    state_type& st, std::string_view& value) const -> bool {
  const char* p = st.pos;

  const char c = *p;

  const bool string = c == '"';
  const char* const first = p + (string ? 1 : 0);
  if (string) {
    p = string_end(first, st.end);
    if (p == st.end) return false;
  } else {
    p = first;
    while (Padding != InputPadding::none || p < st.end) {
      const auto byte = static_cast<std::uint8_t>(*p);
      if (hosq::json::detail::fast_byte_classes[byte] & 2) break;
      ++p;
    }
  }

  const auto length = static_cast<std::size_t>(p - first);
  const auto parsed = std::string_view(first, length);
  st.current = make_tok(off(st, first), length, TokenType::Scalar,
                        string ? kStrCtx : kLitCtx);
  st.pos = p + (string ? 1 : 0);
  st.expect = JsonFastExpect::comma_delimiter;
  clear_success_error(st);
  value = parsed;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_read_member_boolean(
    state_type& st, bool& value) const -> bool {
  const char* p = st.pos;

  const bool string = *p == '"';
  const char* const first = p + (string ? 1 : 0);
  const auto available = static_cast<std::size_t>(st.end - first);
  std::size_t length{};
  bool parsed{};
  if (available >= 4 && std::memcmp(first, "true", 4) == 0) {
    length = 4;
    parsed = true;
  } else if (available >= 5 && std::memcmp(first, "false", 5) == 0) {
    length = 5;
    parsed = false;
  } else {
    return false;
  }

  p = first + length;
  if (string) {
    if (p == st.end || *p != '"') return false;
  } else if (p != st.end &&
             !(hosq::json::detail::fast_byte_classes[static_cast<std::uint8_t>(
                   *p)] &
               2)) {
    return false;
  }

  st.current = make_tok(off(st, first), length, TokenType::Scalar,
                        string ? kStrCtx : kLitCtx);
  st.pos = p + (string ? 1 : 0);
  st.expect = JsonFastExpect::comma_delimiter;
  clear_success_error(st);
  value = parsed;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class T>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_read_member_number(
    state_type& st, T& value) const -> bool {
  const char* p = st.pos;
  const bool string = *p == '"';
  const char* first = p + (string ? 1 : 0);
  T parsed{};
  const auto result = parse_number(first, st.end, parsed);
  if (result.ec != std::errc{}) return false;
  p = result.ptr;
  const bool complete =
      string ? p < st.end && *p == '"'
             : p == st.end || static_cast<unsigned char>(*p) <= ' ' ||
                   *p == ',' || *p == '}' || *p == ']' || *p == ':';
  if (!complete) return false;
  st.current = make_tok(off(st, first), static_cast<std::size_t>(p - first),
                        TokenType::Scalar, string ? kStrCtx : kLitCtx);
  st.pos = p + (string ? 1 : 0);
  st.expect = JsonFastExpect::comma_delimiter;
  clear_success_error(st);
  value = parsed;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class T, std::size_t N>
  requires decode::detail::Number<T>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_read_number_array(
    state_type& st, std::array<T, N>& value) const -> bool {
  if (st.error_flag || st.expect != JsonFastExpect::value_or_end ||
      st.ctx_size == 0 || st.ctx_stack[st.ctx_size - 1] != 0 ||
      st.current.type != TokenType::ArrayBegin) {
    return false;
  }

  const char* p = st.pos;
  std::array<T, N> parsed{};

  for (std::size_t index = 0; index < N; ++index) {
    if (!skip_whitespace(p, st.end)) return false;

    const bool string = *p == '"';
    if constexpr (!std::integral<T>) {
      if (!string && !is_num_start(*p)) return false;
    }
    const char* first = p + (string ? 1 : 0);
    const auto result = parse_number(first, st.end, parsed[index]);
    if (result.ec != std::errc{}) return false;

    p = result.ptr;
    if (string) {
      if (p == st.end || *p != '"') return false;
      ++p;
    }

    if (!skip_whitespace(p, st.end)) return false;
    if (index + 1 < N) {
      if (*p != ',') return false;
      ++p;
    }
  }

  if constexpr (N == 0) {
    if (!skip_whitespace(p, st.end)) return false;
  }
  if (*p != ']') return false;

  value = parsed;
  st.current = make_tok(off(st, p), 1, TokenType::ArrayEnd, kNoneCtx);
  st.pos = p + 1;
  pop_ctx(st);
  st.expect = JsonFastExpect::comma_delimiter;
  clear_success_error(st);
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class... Handlers, class ScanKey, bool DeferredKey>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::match_const_key(
    state_type& st, std::tuple<Handlers...>& handlers, ScanKey scan_key,
    std::bool_constant<DeferredKey>) const -> bool {
  constexpr bool plain_keys =
      (detail::plain_member_key(Handlers::view()) && ...);
  if constexpr (plain_keys) {
    auto& tok = st.current;
    if (!st.error_flag && tok.type == TokenType::Scalar &&
        tok.context == kStrCtx && tok.length == unresolved_length) {
      for (;;) {
        const char* first = st.begin + tok.offset;
        auto commit = [&](std::size_t length) -> auto {
          tok.length = length;
          st.pos = first + length + 1;
        };
        if (meta::match_terminated<'"'>(std::string_view(first, st.end - first),
                                        handlers, commit))
          return true;
        const char* end = plain_key_end(first, st.end);
        if (end == st.end || *end != '"') break;
        if constexpr (DeferredKey) {
          // Only the standard skip pair permits bypassing its callbacks.
          // Continue at the next key; a final member or uncertain prefix
          // stays on the ordinary path, including its exact error handling.
          if constexpr (builtin_member_skip()) {
            if (try_skip_scalar_member(st, end + 1)) continue;
          }
        } else {
          (void)scan_key();
        }
        return false;
      }
    }
  }
  const std::string_view raw = scan_key();
  if (raw.find('\\') == std::string_view::npos) {
    return meta::match(raw, handlers);
  }
  if constexpr (StorageMode == FrameStorage::fixed) {
    // A key larger than every schema key cannot match. Still finish
    // validating its escapes, without retaining overflow bytes.
    constexpr auto capacity =
        std::max({std::size_t{1}, Handlers::view().size()...});

    struct Scratch {
      std::array<char, capacity> bytes{};
      std::size_t size = 0;
      bool overflow = false;

      void append(const char* data, std::size_t n) {
        if (overflow || n > capacity - size) {
          overflow = true;
          return;
        }
        std::memcpy(bytes.data() + size, data, n);
        size += n;
      }
    } unescaped;

    if (!::hosq::detail::string_codec::read_escaped_string<false>(
            raw.data(), raw.data(), raw.data() + raw.size(), unescaped)) {
      report_error(st, {ErrorCode::invalid_escape, st.current.offset,
                        "invalid JSON member name"});
      return false;
    }
    return !unescaped.overflow &&
           meta::match(std::string_view(unescaped.bytes.data(), unescaped.size),
                       handlers);
  } else {
    std::string unescaped;
    if (!::hosq::detail::string_codec::unescape_json_string(raw, unescaped)) {
      report_error(st, {ErrorCode::invalid_escape, st.current.offset,
                        "invalid JSON member name"});
      return false;
    }
    return meta::match(unescaped, handlers);
  }
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::is_round_to_nearest() noexcept
    -> bool {
#if defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
  std::uint64_t fpcr = 0;
  asm volatile("mrs %0, fpcr" : "=r"(fpcr));
  // ARMv8 FPCR.RMode [23:22]: 00 = RN (FE_TONEAREST).
  return (fpcr & (std::uint64_t{3} << 22)) == 0;
#elif defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
  unsigned int mxcsr = 0;
  asm volatile("stmxcsr %0" : "=m"(mxcsr));
  // x86 MXCSR.RC [14:13]: 00 = FE_TONEAREST.
  return (mxcsr & 0x6000u) == 0;
#elif defined(FE_TONEAREST)
  return std::fegetround() == FE_TONEAREST;
#else
  return false;
#endif
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_parse_short_decimal(
    const char* first, const char* end, double& out,
    const char*& parsed_end) noexcept -> bool {
  static constexpr std::array<double, 16> kPow10 = {
      1e0, 1e1, 1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
      1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
  if (first >= end) return false;
  const char* p = first;
  const bool negative = *p == '-';
  if (negative) {
    ++p;
    if (p >= end) return false;
  }
  std::uint64_t mantissa = 0;
  int digits = 0;
  if (*p == '0') {
    ++p;
    if (p < end && static_cast<unsigned char>(*p - '0') <= 9) return false;
  } else {
    const unsigned d0 = static_cast<unsigned char>(*p) - '0';
    if (d0 > 9) return false;
    mantissa = d0;
    digits = 1;
    ++p;
    while (p < end) {
      const unsigned d = static_cast<unsigned char>(*p) - '0';
      if (d > 9) break;
      if (++digits > 15) return false;
      mantissa = mantissa * 10 + d;
      ++p;
    }
  }
  if (p >= end || *p != '.') return false;
  ++p;
  const char* const frac_start = p;
  while (p < end) {
    const unsigned d = static_cast<unsigned char>(*p) - '0';
    if (d > 9) break;
    if (mantissa != 0 || d != 0) {
      if (++digits > 15) return false;
    }
    mantissa = mantissa * 10 + d;
    ++p;
  }
  const auto frac_digits = static_cast<std::size_t>(p - frac_start);
  if (frac_digits == 0 || frac_digits > 15) return false;
  if (p < end && (*p == 'e' || *p == 'E')) return false;
  if (!is_round_to_nearest()) [[unlikely]]
    return false;
  const double value = static_cast<double>(mantissa) / kPow10[frac_digits];
  out = negative ? -value : value;
  parsed_end = p;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class T>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::parse_number(const char* first,
                                                               const char* end,
                                                               T& out)
    -> std::from_chars_result {
  if constexpr (std::integral<T> && sizeof(T) <= sizeof(uint64_t)) {
    const char* p = first;
    bool negative = false;
    if constexpr (std::is_signed_v<T>) {
      if (p != end && *p == '-') {
        negative = true;
        ++p;
      }
    }
    const char* digits = p;
    const uint64_t limit = uint64_t(std::numeric_limits<T>::max()) +
                           static_cast<uint64_t>(negative);
    uint64_t number = 0;
    if constexpr (sizeof(T) >= 4 && std::endian::native == std::endian::little) {
      // Every group within digits10 fits without an overflow check.
      for (int group_index = 0;
           group_index < std::numeric_limits<T>::digits10 / 8; ++group_index) {
        if (padding_bytes < 8 && end - p < 8) break;
        uint64_t bytes{};
        std::memcpy(&bytes, p, 8);
        if (((bytes + 0x4646464646464646ULL) | (bytes - 0x3030303030303030ULL)) &
            0x8080808080808080ULL)
          break;
        uint64_t group = bytes & 0x0f0f0f0f0f0f0f0fULL;
        group = (group * 10 + (group >> 8)) & 0x00ff00ff00ff00ffULL;
        group = (group * 100 + (group >> 16)) & 0x0000ffff0000ffffULL;
        group = (group * 10000 + (group >> 32)) & 0xffffffffULL;
        number = number * 100000000ULL + group;
        p += 8;
      }
    }
    constexpr std::ptrdiff_t safe_digits = std::numeric_limits<T>::digits10;
    // One more digit can still fit. Leave longer runs (including leading
    // zeroes) to the backend without scanning them twice.
    const char* stop =
        digits +
        (end - digits < (safe_digits + 1) ? end - digits : (safe_digits + 1));
    uint64_t prefix = number;
    while (p != stop) {
      const auto digit =
          static_cast<unsigned>(static_cast<unsigned char>(*p)) - '0';
      if (digit > 9) break;
      prefix = number;
      number = number * 10 + digit;
      ++p;
    }
    const auto count = p - digits;
    // At the first possibly overflowing length the prefix still fits.
    if (count == 0 ||
        (count > safe_digits &&
         ((p != end &&
           static_cast<unsigned>(static_cast<unsigned char>(*p)) - '0' <= 9) ||
          prefix > limit / 10 ||
          (prefix == limit / 10 &&
           static_cast<unsigned>(p[-1] - '0') > limit % 10))))
      return hosq::detail::number_from_chars<T, true>(first, end, out);
    if constexpr (std::is_signed_v<T>) {
      if (negative && number != 0)
        out = T(-static_cast<T>(number - 1) - 1);
      else
        out = static_cast<T>(number);
    } else {
      out = static_cast<T>(number);
    }
    return {.ptr = p, .ec = std::errc{}};
  } else if constexpr (std::same_as<T, double>) {
    const char* parsed_end = nullptr;
    if (try_parse_short_decimal(first, end, out, parsed_end)) [[likely]] {
      return {.ptr = parsed_end, .ec = std::errc{}};
    }
    return hosq::detail::number_from_chars<T, true>(first, end, out);
  } else {
    return hosq::detail::number_from_chars<T, true>(first, end, out);
  }
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_read_binary64(
    const char* first, const char* end, double& out, const char*& parsed_end)
    -> bool {
  double value{};
  const auto result = json::detail::binary64_prefix(first, end, value);
  if (result.ec != std::errc{} ||
      (result.ptr != end &&
       !(json::detail::fast_byte_classes[static_cast<unsigned char>(
             *result.ptr)] &
         2)))
    return false;
  out = value;
  parsed_end = result.ptr;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class T, bool Floating>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_parse_typed_number(
    const char* first, const char* end, T& out, const char*& parsed_end)
    -> bool {
  if constexpr (!Floating) {
    if (first >= end) return false;
    const bool negative = *first == '-';
    if constexpr (std::unsigned_integral<T>) {
      if (negative) return false;
    }
    const char* digits = first + negative;
    if (digits >= end) return false;
    if (*digits == '0') {
      if (digits + 1 < end &&
          !(json::detail::fast_byte_classes[static_cast<unsigned char>(
                digits[1])] &
            2))
        return false;
      out = 0;
      parsed_end = digits + 1;
      return true;
    }
    if (*digits < '1' || *digits > '9') return false;
    T val{};
    const auto res = parse_number(first, end, val);
    if (res.ec != std::errc{}) return false;
    const char* q = res.ptr;
    if (q < end &&
        !(json::detail::fast_byte_classes[static_cast<unsigned char>(*q)] & 2))
      return false;
    out = val;
    parsed_end = q;
    return true;
  } else if constexpr (std::same_as<T, double>) {
    return try_read_binary64(first, end, out, parsed_end);
  }
  return false;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class T, bool Into>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_number_impl(
    const state_type& st, T& value) const -> bool {
  const auto& tok = current_token(st);
  if (tok.type == TokenType::Scalar && tok.length == unresolved_length &&
      (tok.context == kStrCtx || tok.context == kLitCtx)) {
    const char* first = st.begin + tok.offset;
    T parsed{};
    const auto result = parse_number(first, st.end, parsed);
    if (result.ec == std::errc{}) {
      const char* p = result.ptr;
      const bool string = tok.context == kStrCtx;
      const bool complete =
          string ? p < st.end && *p == '"'
                 : p == st.end || static_cast<unsigned char>(*p) <= ' ' ||
                       *p == ',' || *p == '}' || *p == ']' || *p == ':';
      if (complete) {
        tok.length = static_cast<std::size_t>(p - first);
        st.pos = p + (string ? 1 : 0);
        value = parsed;
        return true;
      }
    }
  }
  return read_number_fallback<T, Into>(st, value);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <class T, bool Into>
HOSQ_COLD_NOINLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_number_fallback(
    const state_type& st, T& value) const -> bool {
  (void)ext::ScanScalar<FastReader>::resolved(*this, st);
  if constexpr (Into)
    ext::DecodeNumberIntoDefault<FastReader>::read(*this, st, value);
  else
    value = ext::DecodeNumberDefault<FastReader>::template read<T>(*this, st);
  return hosq::detail::reader_error(*this, st).is_ok();
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_COLD_NOINLINE void inline FastReader<MaxDepth, Padding, Mode, StorageMode>::
    report_error(const state_type& st, Error err) const noexcept {
  if (!st.error_flag) {
    st.last_error = err;
    st.error_flag = true;
  }
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
inline void FastReader<MaxDepth, Padding, Mode, StorageMode>::clear_error(
    const state_type& st) const noexcept {
  st.error_flag = false;
  st.last_error = Error::ok();
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::current_token(
    const state_type& st) const noexcept -> const Token& {
  if (st.error_flag) [[unlikely]]
    return st.error_token;
  return st.current;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::current_token(
    state_type& st) const noexcept -> Token& {
  if (st.error_flag) [[unlikely]]
    return st.error_token;
  return st.current;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto FastReader<MaxDepth, Padding, Mode, StorageMode>::error(
    const state_type& st) const noexcept -> Error {
  return st.last_error;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto FastReader<MaxDepth, Padding, Mode, StorageMode>::input(
    const state_type& st) const noexcept -> BytesView {
  return BytesView::from_string_view(st.input_view);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::string_end(
    const char* p, const char* end) noexcept -> const char* {
  constexpr std::size_t width = 16;
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
  while (end - p >= static_cast<std::ptrdiff_t>(width)) {
    const auto bytes = vld1q_u8(::hosq::detail::byte_data(p));
    const auto flags = vorrq_u8(vceqq_u8(bytes, vdupq_n_u8('"')),
                                vceqq_u8(bytes, vdupq_n_u8('\\')));
    if (vmaxvq_u8(flags) == 0) {
      p += width;
      continue;
    }
    const auto nibbles = vshrn_n_u16(vreinterpretq_u16_u8(flags), 4);
    p += std::countr_zero(vget_lane_u64(vreinterpret_u64_u8(nibbles), 0)) / 4;
    if (*p == '"') return p;
    if (end - p < 2) return end;
    p += 2;
  }
#elif defined(__SSE2__)
  while (end - p >= static_cast<std::ptrdiff_t>(width)) {
    __m128i bytes;
    std::memcpy(&bytes, p, sizeof(bytes));
    const auto flags = _mm_or_si128(_mm_cmpeq_epi8(bytes, _mm_set1_epi8('"')),
                                    _mm_cmpeq_epi8(bytes, _mm_set1_epi8('\\')));
    const auto mask = static_cast<std::uint32_t>(_mm_movemask_epi8(flags));
    if (mask == 0) {
      p += width;
      continue;
    }
    p += std::countr_zero(mask);
    if (*p == '"') return p;
    if (end - p < 2) return end;
    p += 2;
  }
#else
  while (end - p >= static_cast<std::ptrdiff_t>(width)) {
    // A local copy makes independence from the input explicit to the
    // optimizer. The optimized loop keeps these bytes in registers.
    std::array<unsigned char, width> matches;
    std::memcpy(matches.data(), p, width);
#if defined(__clang__)
    // Early scalar unrolling prevents loop vectorization in Clang.
#pragma clang loop unroll(disable)
#endif
    for (auto& byte : matches) {
      byte = static_cast<unsigned char>(-int((byte == '"') | (byte == '\\')));
    }
    const auto words = std::bit_cast<std::array<uint64_t, 2>>(matches);
    const uint64_t bits = words[0] ? words[0] : words[1];
    if (bits == 0) {
      p += width;
      continue;
    }
    std::size_t offset = words[0] ? 0 : 8;
    if constexpr (std::endian::native == std::endian::little) {
      offset += std::countr_zero(bits) / 8;
    } else if constexpr (std::endian::native == std::endian::big) {
      offset += std::countl_zero(bits) / 8;
    } else {
      offset = 0;
      while (!matches[offset]) ++offset;
    }
    p += offset;
    if (*p == '"') return p;
    if (end - p < 2) return end;
    p += 2;
  }
#endif
  while (p < end) {
    if (*p == '"') return p;
    if (*p == '\\') {
      if (end - p < 2) return end;
      p += 2;
    } else {
      ++p;
    }
  }
  return end;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::resolve_skip(
    state_type& st) const noexcept -> bool {
  if (st.current.length != unresolved_length) return true;
  if (st.current.context ==
      static_cast<std::uint8_t>(JsonTokenContext::string)) {
    const char* p = string_end(st.begin + st.current.offset, st.end);
    if (p != st.end) {
      st.current.length =
          static_cast<std::size_t>(p - (st.begin + st.current.offset));
      st.pos = p + 1;
      return true;
    }
    st.last_error = hosq::detail::ErrorInfo{
        .code = ErrorCode::unexpected_eof,
        .offset = static_cast<std::size_t>(st.end - st.begin),
        .detail = "unterminated string while skipping scalar"};
    return false;
  } else {
    // literal
    const char* p = st.begin + st.current.offset;
    while (Padding != InputPadding::none || p < st.end) {
      const auto c = static_cast<std::uint8_t>(*p);
      if (hosq::json::detail::fast_byte_classes[c] & 2) break;
      ++p;
    }
    st.current.length =
        static_cast<std::size_t>(p - (st.begin + st.current.offset));
    st.pos = p;
    return true;
  }
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
inline auto FastReader<MaxDepth, Padding, Mode, StorageMode>::plain_key_end(
    const char* first, const char* end) noexcept -> const char* {
  return first + ::hosq::detail::string_codec::find_plain_prefix_simd<true>(
                     first, static_cast<std::size_t>(end - first));
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::try_skip_scalar_member(
    state_type& st, const char* p) const noexcept -> bool {
  if (!skip_whitespace(p, st.end) || *p != ':') return false;
  ++p;
  if (!skip_whitespace(p, st.end)) return false;
  if (*p == '"') {
    p = string_end(p + 1, st.end);
    if (p == st.end) return false;
    ++p;
  } else {
    if (!is_num_start(*p) && *p != 't' && *p != 'f' && *p != 'n') return false;
    ++p;
    while (p != st.end &&
           !(detail::fast_byte_classes[static_cast<unsigned char>(*p)] & 2))
      ++p;
  }
  if (!skip_whitespace(p, st.end) || *p != ',') return false;
  ++p;
  if (!skip_whitespace(p, st.end) || *p != '"') return false;

  // No state is changed until both this scalar member and the next key's
  // opening quote are known. Containers and errors use the existing fallback.
  st.pos = p + 1;
  st.current = lazy_scalar(off(st, p + 1), kStrCtx);
  st.expect = JsonFastExpect::colon_delimiter;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto FastReader<MaxDepth, Padding, Mode, StorageMode>::is_ws(
    char c) noexcept -> bool {
  return (detail::fast_byte_classes[static_cast<unsigned char>(c)] & 1) != 0;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::skip_ws_generic(
    const char*& p, const char* end) noexcept -> bool {
  if constexpr (Padding != InputPadding::none) {
    while (is_ws(*p)) ++p;
  } else {
    while (p < end && is_ws(*p)) ++p;
  }
  return p < end;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
inline auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::skip_ws_pretty_slow(
    const char*& p, const char* end) noexcept -> bool {
  if constexpr (Padding != InputPadding::none) {
    if (*p == '\n') ++p;
    if (*p == ' ') {
      if constexpr (padding_bytes >= 8) {
        while (std::memcmp(p, "        ", 8) == 0) p += 8;
      } else {
        while (end - p >= 8 && std::memcmp(p, "        ", 8) == 0) p += 8;
      }
      if (std::memcmp(p, "    ", 4) == 0) p += 4;
    }
    while (is_ws(*p)) ++p;
  } else {
    if (*p == '\n') {
      ++p;
      if (p == end) return false;
    }
    if (*p == ' ') {
      while (end - p >= 8 && std::memcmp(p, "        ", 8) == 0) p += 8;
      if (end - p >= 4 && std::memcmp(p, "    ", 4) == 0) p += 4;
    }
    while (p < end && is_ws(*p)) ++p;
  }
  return p < end;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::skip_ws_pretty(
    const char*& p, const char* end) noexcept -> bool {
  if (!is_ws(*p)) return true;
  if (*p == ' ' && p + 1 < end && !is_ws(p[1])) {
    ++p;
    return true;
  }
  return skip_ws_pretty_slow(p, end);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::skip_whitespace(
    const char*& p, const char* end) noexcept -> bool {
  if (p >= end) return false;
  if constexpr (Mode == WhitespaceMode::Compact) {
    return is_ws(*p) ? skip_ws_generic(p, end) : true;
  } else if constexpr (Mode == WhitespaceMode::Pretty) {
    return skip_ws_pretty(p, end);
  } else {
    // Auto makes a local choice from the byte we had to inspect anyway.
    return is_ws(*p) ? skip_ws_pretty(p, end) : true;
  }
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto FastReader<MaxDepth, Padding, Mode, StorageMode>::off(
    const state_type& st, const char* p) noexcept -> std::size_t {
  return static_cast<std::size_t>(p - st.begin);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::is_num_start(char c) noexcept
    -> bool {
  return c == '-' || (c >= '0' && c <= '9');
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::make_tok(
    std::size_t o, std::size_t len, TokenType type, std::uint8_t ctx) noexcept
    -> Token {
  return {.offset = o, .length = len, .type = type, .context = ctx};
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::lazy_scalar(
    std::size_t content_off, std::uint8_t ctx) noexcept -> Token {
  return make_tok(content_off, unresolved_length, TokenType::Scalar, ctx);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::push_ctx(
    state_type& st, std::uint8_t kind, std::size_t err_off) const noexcept
    -> bool {
  if (st.ctx_size >= MaxDepth) [[unlikely]] {
    st.last_error =
        hosq::detail::ErrorInfo{.code = ErrorCode::depth_limit_exceeded,
                                .offset = err_off,
                                .detail = "fast reader container depth limit"};
    return false;
  }
  st.ctx_stack[st.ctx_size++] = kind;
  return true;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::pop_ctx(
    state_type& st) const noexcept -> void {
  if (st.ctx_size > 0) --st.ctx_size;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>

HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::in_object(
    const state_type& st) const noexcept -> bool {
  return st.ctx_size > 0 && st.ctx_stack[st.ctx_size - 1] == 1;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
inline auto FastReader<MaxDepth, Padding, Mode, StorageMode>::read_one(
    state_type& st, Token& out) const noexcept -> bool {
  switch (st.expect)
    [[likely]] {
      case JsonFastExpect::value:
        return read_value(st, out);
      case JsonFastExpect::value_or_end:
        return read_value_or_array_end(st, out);
      case JsonFastExpect::key_or_end:
        return read_key(st, true, out);
      case JsonFastExpect::colon_delimiter:
        return read_colon_then_value(st, out);
      case JsonFastExpect::comma_delimiter:
        return read_comma_or_close(st, out);
    }
  st.last_error =
      hosq::detail::ErrorInfo{.code = ErrorCode::invalid_state,
                              .detail = "unknown fast reader expectation state"};
  return false;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <JsonTokenContext Kind>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_value(
    state_type& st, Token& out) const noexcept -> bool {
  const char* p = st.pos;

  if (!skip_whitespace(p, st.end)) [[unlikely]] {
    st.pos = p;
    st.last_error = hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_eof,
                                            .offset = off(st, p),
                                            .detail = "expected JSON value"};
    return false;
  }

  const char c = *p;

  auto string_value = [&]() -> auto {
    const auto o = off(st, p);
    st.expect = JsonFastExpect::comma_delimiter;
    st.pos = p + 1;

    out.offset = o + 1;
    out.length = unresolved_length;
    out.type = TokenType::Scalar;
    out.context = kStrCtx;
    return true;
  };
  auto literal_value = [&]() -> auto {
    const auto o = off(st, p);
    st.expect = JsonFastExpect::comma_delimiter;
    st.pos = p;

    out.offset = o;
    out.length = unresolved_length;
    out.type = TokenType::Scalar;
    out.context = kLitCtx;
    return true;
  };
  if constexpr (Kind == JsonTokenContext::literal) {
    if (is_num_start(c) || c == 't' || c == 'f' || c == 'n')
      return literal_value();
    if (c == '"') return string_value();
  } else {
    if (c == '"') return string_value();
    if (is_num_start(c) || c == 't' || c == 'f' || c == 'n')
      return literal_value();
  }

  if (c == '{') {
    const auto o = off(st, p);
    if (!push_ctx(st, 1, o)) [[unlikely]] {
      return false;
    }
    st.expect = JsonFastExpect::key_or_end;
    st.pos = p + 1;

    out.offset = o;
    out.length = 1;
    out.type = TokenType::ObjectBegin;
    out.context = kNoneCtx;
    return true;
  }

  if (c == '[') {
    const auto o = off(st, p);
    if (!push_ctx(st, 0, o)) [[unlikely]] {
      return false;
    }
    st.expect = JsonFastExpect::value_or_end;
    st.pos = p + 1;

    out.offset = o;
    out.length = 1;
    out.type = TokenType::ArrayBegin;
    out.context = kNoneCtx;
    return true;
  }

  const auto o = off(st, p);
  st.pos = p;
  st.last_error = hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_token,
                                          .offset = o,
                                          .detail = "expected JSON value"};
  return false;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <JsonTokenContext Kind>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_value_or_array_end(
    state_type& st, Token& out) const noexcept -> bool {
  const char* p = st.pos;
  if (!skip_whitespace(p, st.end)) [[unlikely]] {
    st.pos = p;
    st.last_error =
        hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_eof,
                                .offset = off(st, p),
                                .detail = "expected array value or end"};
    return false;
  }
  if (*p == ']') {
    pop_ctx(st);
    st.expect = JsonFastExpect::comma_delimiter;
    st.pos = p + 1;
    out = make_tok(off(st, p), 1, TokenType::ArrayEnd, kNoneCtx);
    return true;
  }
  st.pos = p;
  return read_value<Kind>(st, out);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_key(
    state_type& st, bool allow_end, Token& out) const noexcept -> bool {
  const char* p = st.pos;
  if (!skip_whitespace(p, st.end)) [[unlikely]] {
    st.pos = p;
    st.last_error =
        hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_eof,
                                .offset = off(st, p),
                                .detail = "expected object key or end"};
    return false;
  }

  const char c = *p;
  const std::size_t o = off(st, p);

  if (c == '"') {
    st.expect = JsonFastExpect::colon_delimiter;
    st.pos = p + 1;
    out = lazy_scalar(o + 1, kStrCtx);
    return true;
  }

  if (allow_end && c == '}') {
    pop_ctx(st);
    st.expect = JsonFastExpect::comma_delimiter;
    st.pos = p + 1;
    out = make_tok(o, 1, TokenType::ObjectEnd, kNoneCtx);
    return true;
  }

  st.pos = p;
  st.last_error = hosq::detail::ErrorInfo{
      .code = ErrorCode::unexpected_token,
      .offset = o,
      .detail = "expected object key string or object end"};
  return false;
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <JsonTokenContext Kind>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_colon_then_value(
    state_type& st, Token& out) const noexcept -> bool {
  if (st.current.length == unresolved_length) {
    if (!resolve_skip(st)) [[unlikely]]
      return false;
  }
  const char* p = st.pos;
  if (!skip_whitespace(p, st.end)) [[unlikely]] {
    st.pos = p;
    st.last_error =
        hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_eof,
                                .offset = off(st, p),
                                .detail = "expected ':' after object key"};
    return false;
  }
  if (*p != ':') [[unlikely]] {
    st.pos = p;
    st.last_error =
        hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_token,
                                .offset = off(st, p),
                                .detail = "expected ':' after object key"};
    return false;
  }
  ++p;
  st.expect = JsonFastExpect::value;
  st.pos = p;
  return read_value<Kind>(st, out);
}

template <std::size_t MaxDepth, InputPadding Padding, WhitespaceMode Mode,
          FrameStorage StorageMode>
template <JsonTokenContext Kind>
HOSQ_ALWAYS_INLINE auto
FastReader<MaxDepth, Padding, Mode, StorageMode>::read_comma_or_close(
    state_type& st, Token& out) const noexcept -> bool {
  if (st.current.length == unresolved_length) {
    if (!resolve_skip(st)) [[unlikely]]
      return false;
  }
  const char* p = st.pos;
  if (!skip_whitespace(p, st.end)) {
    st.pos = p;
    if (st.ctx_size == 0) {
      out = make_tok(off(st, p), 0, TokenType::End, kNoneCtx);
      return true;
    }
    st.last_error =
        hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_eof,
                                .offset = off(st, p),
                                .detail = "expected comma or container end"};
    return false;
  }

  const char c = *p;
  const std::size_t o = off(st, p);

  if (st.ctx_size == 0) [[unlikely]] {
    st.pos = p;
    st.last_error = hosq::detail::ErrorInfo{
        .code = ErrorCode::trailing_data,
        .offset = o,
        .detail = "non-whitespace data after root value"};
    return false;
  }

  if (c == ',') {
    st.pos = p + 1;
    if (in_object(st)) {
      return read_key(st, false, out);
    } else {
      return read_value<Kind>(st, out);
    }
  }

  if (c == '}') {
    if (!in_object(st)) [[unlikely]] {
      st.pos = p;
      st.last_error = hosq::detail::ErrorInfo{
          .code = ErrorCode::unexpected_token,
          .offset = o,
          .detail = "expected array end, found object end"};
      return false;
    }
    pop_ctx(st);
    st.expect = JsonFastExpect::comma_delimiter;
    st.pos = p + 1;
    out = make_tok(o, 1, TokenType::ObjectEnd, kNoneCtx);
    return true;
  }

  if (c == ']') {
    if (in_object(st)) [[unlikely]] {
      st.pos = p;
      st.last_error = hosq::detail::ErrorInfo{
          .code = ErrorCode::unexpected_token,
          .offset = o,
          .detail = "expected object end, found array end"};
      return false;
    }
    pop_ctx(st);
    st.expect = JsonFastExpect::comma_delimiter;
    st.pos = p + 1;
    out = make_tok(o, 1, TokenType::ArrayEnd, kNoneCtx);
    return true;
  }

  st.pos = p;
  st.last_error =
      hosq::detail::ErrorInfo{.code = ErrorCode::unexpected_token,
                              .offset = o,
                              .detail = "expected comma or container end"};
  return false;
}

}  // namespace hosq::json

namespace hosq::detail {

template <std::size_t MaxDepth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
inline auto
DiagnosticReplayReader<json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
    next_token(type& reader, typename type::state_type& state) -> bool {
  return reader.next_token(state) &&
         (reader.current_token(state).type != TokenType::Scalar ||
          reader.resolve_skip(state));
}

template <std::size_t MaxDepth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
inline auto
ReaderErrorAccess<json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::get(
    const Reader&, const typename Reader::state_type& state) -> ErrorState {
  return {state.last_error.code};
}

template <std::size_t MaxDepth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
inline void
ReaderErrorAccess<json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
    report(const Reader&, const typename Reader::state_type& state,
           ErrorInfo error) {
  if (!state.error_flag) {
    state.last_error = error;
    state.error_flag = true;
  }
}

}  // namespace hosq::detail

namespace hosq::ext {

template <std::size_t Depth, json::InputPadding Padding,
          FrameStorage StorageMode>
template <class Function>
HOSQ_ALWAYS_INLINE auto ReaderDispatch<
    json::FastReader<Depth, Padding, json::WhitespaceMode::Auto, StorageMode>>::
operator()(json::FastReader<Depth, Padding, json::WhitespaceMode::Auto,
                            StorageMode>& reader,
           json::JsonFastReaderState<Depth, StorageMode>& state,
           Function&& function) const -> decltype(auto) {
  return reader.with_reader(state, std::forward<Function>(function));
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
ScanScalar<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(json::detail::MemberInput<Reader, Key>, Context&) const
    -> json::detail::MemberInput<Reader, Key, true> {
  return {};
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
ScanScalar<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const DecodeContext<T, Reader, Phase>&) const
    -> json::detail::ScalarInput<Reader> {
  return {};
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
ScanScalar<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
    resolved(const DecodeContext<T, Reader, Phase>& ctx) -> ScalarView {
  return resolved(ctx.reader(), ctx.reader_state());
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto ScanScalar<hosq::json::FastReader<
    MaxDepth, Padding, Mode, StorageMode>>::resolved(const Reader& reader,
                                                     const State& st)
    -> ScalarView {
  auto& tok = reader.current_token(st);

  if (tok.type != TokenType::Scalar) [[unlikely]] {
    hosq::detail::report_reader_error(
        reader, st,
        hosq::detail::ErrorInfo{
            .code = ErrorCode::type_mismatch,
            .offset = tok.offset,
            .detail = "fast scan scalar expected scalar token"});
    return {};
  }

  if (tok.length == unresolved_length) {
    resolve_scalar(reader, st, tok);
  } else {
    advance_resolved(st, tok);
  }
  return {};
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto ScanScalar<hosq::json::FastReader<
    MaxDepth, Padding, Mode, StorageMode>>::advance_resolved(const State& st,
                                                             const Token& tok)
    -> void {
  if (tok.context == static_cast<std::uint8_t>(JsonTokenContext::string)) {
    st.pos = st.begin + tok.offset + tok.length + 1;
    return;
  }
  st.pos = st.begin + tok.offset + tok.length;
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto ScanScalar<hosq::json::FastReader<
    MaxDepth, Padding, Mode, StorageMode>>::resolve_scalar(const Reader& reader,
                                                           const State& st,
                                                           const Token& tok)
    -> void {
  if (tok.context == static_cast<std::uint8_t>(JsonTokenContext::string)) {
    const char* const content = st.begin + tok.offset;
    const char* p = Reader::string_end(content, st.end);
    if (p != st.end) {
      tok.length = static_cast<std::size_t>(p - content);
      st.pos = p + 1;
      return;
    }
  } else if (tok.context ==
             static_cast<std::uint8_t>(JsonTokenContext::literal)) {
    const char* const lit_start = st.begin + tok.offset;
    const char* p = lit_start;
    while (Padding != hosq::json::InputPadding::none || p < st.end) {
      const auto c = static_cast<std::uint8_t>(*p);
      if (hosq::json::detail::fast_byte_classes[c] & 2) break;
      ++p;
    }
    tok.length = static_cast<std::size_t>(p - lit_start);
    st.pos = p;
    return;
  } else {
    hosq::detail::report_reader_error(
        reader, st,
        hosq::detail::ErrorInfo{
            .code = ErrorCode::type_mismatch,
            .offset = tok.offset,
            .detail = "fast scalar resolver found unknown context"});
    return;
  }

  hosq::detail::report_reader_error(
      reader, st,
      hosq::detail::ErrorInfo{
          .code = ErrorCode::unexpected_eof,
          .offset = static_cast<std::size_t>(st.end - st.begin),
          .detail = "unterminated string while resolving scalar",
      });
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeSkipValue<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ScalarView&, DecodeContext<T, Reader, Phase>&) const -> void {}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeSkipValue<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx) const
    -> void {
  skip_container(ctx, TokenType::ObjectBegin, '}');
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeSkipValue<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx) const
    -> void {
  skip_container(ctx, TokenType::ArrayBegin, ']');
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeSkipValue<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(DecodeContext<T, Reader, Phase>& ctx) const -> void {
  auto& reader = ctx.reader();
  auto& st = ctx.reader_state();
  if constexpr (Phase == TryPhase::normal) {
    if (!reader.next_token(st)) [[unlikely]] {
      return;
    }
  }

  const auto& tok = reader.current_token(st);
  if (tok.type == TokenType::Scalar) {
    skip_scalar(reader, st, tok);
    return;
  }
  if (tok.type == TokenType::ObjectBegin) {
    skip_container(ctx, TokenType::ObjectBegin, '}');
    return;
  }
  if (tok.type == TokenType::ArrayBegin) {
    skip_container(ctx, TokenType::ArrayBegin, ']');
    return;
  }
  hosq::detail::report_reader_error(
      reader, st,
      hosq::detail::ErrorInfo{
          .code = ErrorCode::type_mismatch,
          .offset = tok.offset,
          .detail = "fast decode::skip expected scalar, array, or object"});
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto DecodeSkipValue<hosq::json::FastReader<
    MaxDepth, Padding, Mode, StorageMode>>::skip_scalar(const Reader& reader,
                                                        State& st,
                                                        const Token& tok)
    -> void {
  if (tok.length == unresolved_length) {
    (void)reader.resolve_skip(st);
    return;
  }
  if (tok.context == static_cast<std::uint8_t>(JsonTokenContext::string)) {
    st.pos = st.begin + tok.offset + tok.length + 1;
    return;
  }
  st.pos = st.begin + tok.offset + tok.length;
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
inline void DecodeSkipValue<hosq::json::FastReader<
    MaxDepth, Padding, Mode, StorageMode>>::skip_error(State& st, ErrorCode code,
                                                       std::size_t offset,
                                                       const char* detail) {
  st.last_error =
      hosq::detail::ErrorInfo{.code = code, .offset = offset, .detail = detail};
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto DecodeSkipValue<hosq::json::FastReader<
    MaxDepth, Padding, Mode, StorageMode>>::next_bracket(const char* p,
                                                         const char* end)
    -> const char* {
  const auto bracket = [](unsigned char c) -> auto {
    const auto folded = c | 0x20;
    return folded == '{' || folded == '}';
  };
  while (p != end) {
    if (bracket(*p)) return p;
    if constexpr (std::endian::native == std::endian::little) {
      constexpr uint64_t lanes = 0x0101010101010101ULL;
      bool quoted = false;
      while (end - p >= 8) {
        // Bytes from ',' through '9' include digits and numeric separators.
        // None affect quoting or nesting, including inside a string.
        if (end - p >= 16) {
          std::array<unsigned char, 16> bytes{};
          std::memcpy(bytes.data(), p, bytes.size());
          unsigned char maximum = 0;
          for (const auto c : bytes) {
            const auto d = static_cast<unsigned char>(c - ',');
            if (d > maximum) maximum = d;
          }
          if (maximum <= '9' - ',') {
            p += bytes.size();
            continue;
          }
        }
        std::array<unsigned char, 8> flags{};
        std::memcpy(flags.data(), p, flags.size());
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
        for (auto& c : flags)
          c = (c == '"') | (bracket(c) << 1) | ((c == '\\') << 2);
        const auto word = std::bit_cast<uint64_t>(flags);
        if (word & (lanes << 2)) break;
        const auto parity =
            ((word & lanes) * lanes) ^ -static_cast<uint64_t>(quoted);
        const auto outside = (word >> 1) & lanes & ~parity;
        if (outside) return p + std::countr_zero(outside) / 8;
        quoted = (parity >> 56) & 1;
        p += 8;
      }
      if (quoted) {
        p = Reader::string_end(p, end);
        if (p == end) break;
        ++p;
        continue;
      }
    }
    // Handle an escape-containing block or a short tail. string_end
    // consumes escape pairs, even if one straddles the block boundary.
    const char* stop = p + (end - p < 8 ? end - p : 8);
    while (p < stop) {
      if (bracket(*p)) return p;
      if (*p++ == '"') {
        p = Reader::string_end(p, end);
        if (p == end) return end;
        ++p;
      }
    }
  }
  return end;
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeSkipValue<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
    skip_container(DecodeContext<T, Reader, Phase>& ctx, TokenType expected_type,
                   char expected_close) -> void {
  auto& reader = ctx.reader();
  auto& st = ctx.reader_state();
  const auto& tok = reader.current_token(st);
  if (tok.type != expected_type) [[unlikely]] {
    hosq::detail::report_reader_error(
        reader, st,
        hosq::detail::ErrorInfo{
            .code = ErrorCode::type_mismatch,
            .offset = tok.offset,
            .detail = "fast skip_container got wrong opening token"});
    return;
  }

  // Keep the active close in a local; save only parents when nesting.
  std::array<char, MaxDepth> close_stack{};
  std::size_t depth = 1;
  const char* p = st.pos;
  while ((p = next_bracket(p, st.end)) != st.end) {
    const char c = *p++;
    if (c == '{' || c == '[') {
      if (depth >= MaxDepth) [[unlikely]] {
        skip_error(st, ErrorCode::depth_limit_exceeded,
                   static_cast<std::size_t>(p - 1 - st.begin),
                   c == '{' ? "fast skip object depth limit"
                            : "fast skip array depth limit");
        return;
      }
      close_stack[depth - 1] = expected_close;
      ++depth;
      expected_close = c == '{' ? '}' : ']';
    } else {
      if (c != expected_close) [[unlikely]] {
        skip_error(st, ErrorCode::unexpected_token,
                   static_cast<std::size_t>(p - 1 - st.begin),
                   "fast skip found mismatched container close");
        return;
      }
      if (--depth == 0) {
        st.pos = p;
        st.expect = hosq::json::JsonFastExpect::comma_delimiter;
        if (st.ctx_size > 0) --st.ctx_size;
        return;
      }
      expected_close = close_stack[depth - 1];
    }
  }

  skip_error(st, ErrorCode::unexpected_eof,
             static_cast<std::size_t>(st.end - st.begin),
             "fast skip reached EOF inside container");
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ScalarView&, DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(const ScalarView&, const DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  auto& reader = const_cast<Reader&>(ctx.reader());
  auto& st = const_cast<typename Reader::state_type&>(ctx.reader_state());
  return capture(reader, st, max_depth);
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, TryPhase Phase>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
operator()(DecodeContext<T, Reader, Phase>& ctx, std::size_t max_depth) const
    -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

namespace json_dom_detail {

inline auto hash_key_bytes(const char* p, std::size_t len) noexcept
    -> std::uint64_t {
  std::uint64_t h = 14695981039346656037ULL ^ len;
  while (len >= 8) {
    std::uint64_t w = 0;
    std::memcpy(&w, p, 8);
    h = (h ^ w) * 1099511628211ULL;
    p += 8;
    len -= 8;
  }
  if (len != 0) {
    std::uint64_t tail = 0;
    std::memcpy(&tail, p, len);
    h = (h ^ tail) * 1099511628211ULL;
  }
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdULL;
  h ^= h >> 33;
  return h;
}

inline auto parse_hex4(const char* p, std::uint32_t& out) noexcept -> bool {
  std::uint32_t v = 0;
  for (int i = 0; i < 4; ++i) {
    const auto c = static_cast<unsigned char>(p[i]);
    std::uint32_t d = 0;
    if (c >= '0' && c <= '9')
      d = c - '0';
    else if (c >= 'a' && c <= 'f')
      d = 10u + (c - 'a');
    else if (c >= 'A' && c <= 'F')
      d = 10u + (c - 'A');
    else
      return false;
    v = (v << 4) | d;
  }
  out = v;
  return true;
}

inline auto encode_utf8(std::uint32_t cp, char*& dst) noexcept -> void {
  if (cp <= 0x7fu) {
    *dst++ = static_cast<char>(cp);
  } else if (cp <= 0x7ffu) {
    *dst++ = static_cast<char>(0xc0u | (cp >> 6));
    *dst++ = static_cast<char>(0x80u | (cp & 0x3fu));
  } else if (cp <= 0xffffu) {
    *dst++ = static_cast<char>(0xe0u | (cp >> 12));
    *dst++ = static_cast<char>(0x80u | ((cp >> 6) & 0x3fu));
    *dst++ = static_cast<char>(0x80u | (cp & 0x3fu));
  } else {
    *dst++ = static_cast<char>(0xf0u | (cp >> 18));
    *dst++ = static_cast<char>(0x80u | ((cp >> 12) & 0x3fu));
    *dst++ = static_cast<char>(0x80u | ((cp >> 6) & 0x3fu));
    *dst++ = static_cast<char>(0x80u | (cp & 0x3fu));
  }
}

// Validate UTF-8 and unescape in-place inside the zero-padded arena buffer.
// Caller guarantees `start..cur` is valid plain ASCII and `end` has >= 16 bytes
// of zero padding after it.
inline auto finish_string_in_place(char* start, char* cur, const char* end,
                                   std::uint32_t& out_len, char*& out_next,
                                   std::uint8_t& hint) noexcept -> bool {
  // Scanning for delimiters alone does not validate UTF-8. Validate the
  // non-ASCII run before using it without decoding escapes.
  if (static_cast<unsigned char>(*cur) >= 0x80u) {
#if defined(__aarch64__) && defined(__ARM_NEON)
    namespace codec = ::hosq::detail::string_codec;
    const auto flags = codec::scan_plain_utf8_block(cur);
    if (!codec::has_special_byte(flags)) {
      // Validate long UTF-8 runs while looking for escapes. The remaining
      // block starts on a character boundary, including on malformed input.
      if (end - cur >= 128) {
        cur += ::hosq::detail::plain_utf8_prefix<false>(
            {cur, static_cast<std::size_t>(end - cur)}, nullptr);
      }
      const auto len = codec::find_plain_utf8_prefix_simd(
          cur, static_cast<std::size_t>(end - cur));
      if (!codec::valid_string_tail({cur, len})) return false;
      cur += len;
      if (*cur == '"') {
        hint = ::hosq::detail::kDomPlainJsonString;
        out_len = static_cast<std::uint32_t>(cur - start);
        out_next = cur + 1;
        return true;
      }
    } else {
      const auto len = codec::first_special_byte(flags);
      if (cur[len] == '"' || cur[len] == '\\') {
        // Fast inline validation for short UTF-8 prefix (< 16 bytes).
        const char* p = cur;
        const char* const stop = cur + len;
        while (p < stop) {
          const auto b0 = static_cast<unsigned char>(*p);
          if (b0 >= 0xe1u && b0 <= 0xefu && b0 != 0xedu) {
            if (stop - p < 3) return false;
            const auto b1 = static_cast<unsigned char>(p[1]);
            const auto b2 = static_cast<unsigned char>(p[2]);
            if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) return false;
            p += 3;
          } else if (b0 < 0x80u) {
            ++p;
          } else if (b0 >= 0xc2u && b0 <= 0xdfu) {
            if (stop - p < 2 ||
                (static_cast<unsigned char>(p[1]) & 0xc0u) != 0x80u)
              return false;
            p += 2;
          } else if (b0 == 0xe0u) {
            if (stop - p < 3) return false;
            const auto b1 = static_cast<unsigned char>(p[1]);
            const auto b2 = static_cast<unsigned char>(p[2]);
            if (b1 < 0xa0u || b1 > 0xbfu || (b2 & 0xc0u) != 0x80u) return false;
            p += 3;
          } else if (b0 == 0xedu) {
            if (stop - p < 3) return false;
            const auto b1 = static_cast<unsigned char>(p[1]);
            const auto b2 = static_cast<unsigned char>(p[2]);
            if (b1 < 0x80u || b1 > 0x9fu || (b2 & 0xc0u) != 0x80u) return false;
            p += 3;
          } else if (b0 >= 0xf0u && b0 <= 0xf4u) {
            if (stop - p < 4) return false;
            const auto b1 = static_cast<unsigned char>(p[1]);
            const auto b2 = static_cast<unsigned char>(p[2]);
            const auto b3 = static_cast<unsigned char>(p[3]);
            if ((b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
            if (b0 == 0xf0u && (b1 < 0x90u || b1 > 0xbfu)) return false;
            if (b0 == 0xf4u && (b1 < 0x80u || b1 > 0x8fu)) return false;
            if (b0 >= 0xf1u && b0 <= 0xf3u && (b1 & 0xc0u) != 0x80u)
              return false;
            p += 4;
          } else {
            return false;
          }
        }
        if (cur[len] == '"') {
          hint = ::hosq::detail::kDomPlainJsonString;
          out_len = static_cast<std::uint32_t>(stop - start);
          out_next = cur + len + 1;
          return true;
        }
        cur += len;
      }
    }
#else
    const auto len = ::hosq::detail::string_codec::find_plain_utf8_prefix_simd(
        cur, static_cast<std::size_t>(end - cur));
    if (!::hosq::detail::string_codec::valid_string_tail({cur, len}))
      return false;
    cur += len;
    if (*cur == '"') {
      hint = ::hosq::detail::kDomPlainJsonString;
      out_len = static_cast<std::uint32_t>(cur - start);
      out_next = cur + 1;
      return true;
    }
#endif
  }
  for (;;) {
    const auto c = static_cast<unsigned char>(*cur);
    if (c == '"') {
      out_len = static_cast<std::uint32_t>(cur - start);
      out_next = cur + 1;
      return true;
    }
    if (c == '\\') break;
    if (c < 0x80u) {
      if (c < 0x20u) return false;
      ++cur;
      cur += ::hosq::detail::string_codec::find_plain_prefix_simd<false>(
          cur, static_cast<std::size_t>(end - cur));
    } else if (c >= 0xe1u && c <= 0xefu && c != 0xedu) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) return false;
      cur += 3;
    } else if (c >= 0xc2u && c <= 0xdfu) {
      if ((static_cast<unsigned char>(cur[1]) & 0xc0u) != 0x80u) return false;
      cur += 2;
    } else if (c == 0xe0u) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      if (b1 < 0xa0u || b1 > 0xbfu || (b2 & 0xc0u) != 0x80u) return false;
      cur += 3;
    } else if (c == 0xedu) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      if (b1 < 0x80u || b1 > 0x9fu || (b2 & 0xc0u) != 0x80u) return false;
      cur += 3;
    } else if (c >= 0xf0u && c <= 0xf4u) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      const auto b3 = static_cast<unsigned char>(cur[3]);
      if ((b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
      if (c == 0xf0u && (b1 < 0x90u || b1 > 0xbfu)) return false;
      if (c == 0xf4u && (b1 < 0x80u || b1 > 0x8fu)) return false;
      if (c >= 0xf1u && c <= 0xf3u && (b1 & 0xc0u) != 0x80u) return false;
      cur += 4;
    } else {
      return false;
    }
  }

  // Escaped string: unescape in-place (dst < cur always holds after first '\').
  char* dst = cur;
  for (;;) {
    const auto c = static_cast<unsigned char>(*cur);
    if (c == '"') {
      out_len = static_cast<std::uint32_t>(dst - start);
      out_next = cur + 1;
      return true;
    }
    if (c == '\\') {
      ++cur;
      switch (*cur++) {
        case '"':
          *dst++ = '"';
          break;
        case '\\':
          *dst++ = '\\';
          break;
        case '/':
          *dst++ = '/';
          break;
        case 'b':
          *dst++ = '\b';
          break;
        case 'f':
          *dst++ = '\f';
          break;
        case 'n':
          *dst++ = '\n';
          break;
        case 'r':
          *dst++ = '\r';
          break;
        case 't':
          *dst++ = '\t';
          break;
        case 'u': {
          std::uint32_t cp = 0;
          if (!parse_hex4(cur, cp)) return false;
          cur += 4;
          if (cp >= 0xd800u && cp <= 0xdbffu) {
            if (cur[0] != '\\' || cur[1] != 'u') return false;
            std::uint32_t low = 0;
            if (!parse_hex4(cur + 2, low) || low < 0xdc00u || low > 0xdfffu)
              return false;
            cur += 6;
            cp = 0x10000u + ((cp - 0xd800u) << 10) + (low - 0xdc00u);
          } else if (cp >= 0xdc00u && cp <= 0xdfffu) {
            return false;
          }
          encode_utf8(cp, dst);
          break;
        }
        default:
          return false;
      }
    } else if (c < 0x80u) {
      if (c < 0x20u) return false;
#if defined(__aarch64__) && defined(__AARCH64EL__)
      // Fast single-byte check for 1-char spaces between escapes/UTF-8.
      const auto c1 = static_cast<unsigned char>(cur[1]);
      if (c1 >= 0x80u || c1 == '\\' || c1 == '"' || c1 < 0x20u) {
        *dst++ = *cur++;
        continue;
      }
      // Fast 8-byte SWAR scan + copy for short ASCII runs between escapes.
      constexpr std::uint64_t ones = 0x0101010101010101ULL;
      unsigned blocks = 0;
      for (;;) {
        std::uint64_t word{};
        std::memcpy(&word, cur, 8);
        const auto outside = (word - 0x20 * ones) | (word + ones);
        const auto quote = (word ^ ('"' * ones)) - ones;
        const auto backslash = (word ^ ('\\' * ones)) - ones;
        const auto special = (outside | quote | backslash) & (0x80 * ones);
        if (special != 0) {
          const auto n = static_cast<unsigned>(std::countr_zero(special)) / 8;
          if (n == 0) {
            // DEL is valid JSON text but terminates a plain ASCII block.
            *dst++ = *cur++;
          } else {
            if (n >= 4) {
              std::uint32_t w0{}, w1{};
              std::memcpy(&w0, cur, 4);
              std::memcpy(&w1, cur + n - 4, 4);
              std::memcpy(dst, &w0, 4);
              std::memcpy(dst + n - 4, &w1, 4);
            } else {
              for (unsigned i = 0; i < n; ++i) dst[i] = cur[i];
            }
            dst += n;
            cur += n;
          }
          break;
        }
        std::memcpy(dst, &word, 8);
        dst += 8;
        cur += 8;
        if (++blocks >= 2 && end - cur >= 64) {
          const std::size_t run =
              ::hosq::detail::string_codec::find_plain_prefix_simd<false>(
                  cur, static_cast<std::size_t>(end - cur));
          if (run >= 16) {
            std::memmove(dst, cur, run);
            dst += run;
            cur += run;
            break;
          }
        }
      }
#else
      const auto flags = ::hosq::detail::string_codec::scan_plain_block(cur);
      const std::size_t run16 = std::min<std::size_t>(
          16, ::hosq::detail::string_codec::first_special_byte(flags));
      if (run16 == 16) {
        const std::size_t run =
            16 + ::hosq::detail::string_codec::find_plain_prefix_simd<false>(
                     cur + 16, static_cast<std::size_t>(end - (cur + 16)));
        std::memmove(dst, cur, run);
        dst += run;
        cur += run;
      } else if (run16 <= 1) {
        *dst++ = *cur++;
      } else {
        if (dst + 16 <= cur) {
          std::memcpy(dst, cur, 16);
          dst += run16;
          cur += run16;
        } else {
          for (std::size_t i = 0; i < run16; ++i) *dst++ = *cur++;
        }
      }
#endif
    } else if (c >= 0xe1u && c <= 0xefu && c != 0xedu) {
      if constexpr (std::endian::native == std::endian::little) {
        for (;;) {
          std::uint32_t u{};
          std::memcpy(&u, cur, 4);
          if ((u & 0x00c0c0f0u) != 0x008080e0u) break;
          const std::uint32_t req = u & 0x0000200fu;
          if (req == 0u || req == 0x0000200du) break;
          // dst <= cur - 1, so dst + 3 <= cur + 2 < cur + 3 (never clobbers).
          std::memcpy(dst, &u, 4);
          dst += 3;
          cur += 3;
        }
        if (static_cast<unsigned char>(*cur) >= 0xe1u &&
            static_cast<unsigned char>(*cur) <= 0xefu &&
            static_cast<unsigned char>(*cur) != 0xedu)
          return false;
      } else {
        const auto b1 = static_cast<unsigned char>(cur[1]);
        const auto b2 = static_cast<unsigned char>(cur[2]);
        if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) return false;
        dst[0] = cur[0];
        dst[1] = cur[1];
        dst[2] = cur[2];
        dst += 3;
        cur += 3;
      }
    } else if (c >= 0xc2u && c <= 0xdfu) {
      if ((static_cast<unsigned char>(cur[1]) & 0xc0u) != 0x80u) return false;
      dst[0] = cur[0];
      dst[1] = cur[1];
      dst += 2;
      cur += 2;
    } else if (c == 0xe0u) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      if (b1 < 0xa0u || b1 > 0xbfu || (b2 & 0xc0u) != 0x80u) return false;
      dst[0] = cur[0];
      dst[1] = cur[1];
      dst[2] = cur[2];
      dst += 3;
      cur += 3;
    } else if (c == 0xedu) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      if (b1 < 0x80u || b1 > 0x9fu || (b2 & 0xc0u) != 0x80u) return false;
      dst[0] = cur[0];
      dst[1] = cur[1];
      dst[2] = cur[2];
      dst += 3;
      cur += 3;
    } else if (c >= 0xf0u && c <= 0xf4u) {
      const auto b1 = static_cast<unsigned char>(cur[1]);
      const auto b2 = static_cast<unsigned char>(cur[2]);
      const auto b3 = static_cast<unsigned char>(cur[3]);
      if ((b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
      if (c == 0xf0u && (b1 < 0x90u || b1 > 0xbfu)) return false;
      if (c == 0xf4u && (b1 < 0x80u || b1 > 0x8fu)) return false;
      if (c >= 0xf1u && c <= 0xf3u && (b1 & 0xc0u) != 0x80u) return false;
      dst[0] = cur[0];
      dst[1] = cur[1];
      dst[2] = cur[2];
      dst[3] = cur[3];
      dst += 4;
      cur += 4;
    } else {
      return false;
    }
  }
}

inline auto fast_key_hash(const char* p, std::uint32_t len) noexcept
    -> std::uint32_t {
  std::uint64_t h = len;
  if (len >= 8) {
    std::uint64_t w0 = 0;
    std::uint64_t w1 = 0;
    std::memcpy(&w0, p, 8);
    std::memcpy(&w1, p + len - 8, 8);
    h ^= w0 ^ (w1 * 0x9e3779b185ebca87ULL);
  } else if (len >= 4) {
    std::uint32_t w0 = 0;
    std::uint32_t w1 = 0;
    std::memcpy(&w0, p, 4);
    std::memcpy(&w1, p + len - 4, 4);
    h ^= static_cast<std::uint64_t>(w0) | (static_cast<std::uint64_t>(w1) << 32);
  } else if (len != 0) {
    std::uint64_t w = static_cast<unsigned char>(p[0]);
    if (len > 1)
      w |= static_cast<std::uint64_t>(static_cast<unsigned char>(p[1])) << 8;
    if (len > 2)
      w |= static_cast<std::uint64_t>(static_cast<unsigned char>(p[2])) << 16;
    h ^= w;
  }
  h *= 0x9e3779b185ebca87ULL;
  return static_cast<std::uint32_t>(h ^ (h >> 32));
}

#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
// After the first escape, validate UTF-8 once for the remaining spelling.
// Structural positions stay valid when several escapes share one SIMD block.
inline auto inspect_escaped_string(const char* start, const char* end,
                                   const char* body, std::size_t saved,
                                   std::uint32_t& length) -> const char* {
  namespace codec = ::hosq::detail::string_codec;
  const char* p = start;
  while (p < end) {
    const auto* block = p;
    auto* limit = p + 1;
    std::uint64_t mask = 1;
    if (end - p >= 16) {
      limit = p + 16;
      const auto flags = codec::scan_plain_utf8_block(p);
      const auto pairs = vshrn_n_u16(vreinterpretq_u16_u8(flags), 4);
      mask =
          vget_lane_u64(vreinterpret_u64_u8(pairs), 0) & 0x1111111111111111ULL;
    }
    while (mask) {
      const auto* event = block + std::countr_zero(mask) / 4;
      mask &= mask - 1;
      if (event < p) continue;
      if (*event == '"') {
        const auto bytes = static_cast<std::size_t>(event - body) - saved;
        if (!std::in_range<std::uint32_t>(bytes) ||
            !codec::valid_string_tail(
                {start, static_cast<std::size_t>(event - start)}))
          return nullptr;
        length = static_cast<std::uint32_t>(bytes);
        return event + 1;
      }
      if (*event == '\\') {
        if (end - event < 2) return nullptr;
        if (event[1] == 'u') {
          std::array<char, 4> utf8{};
          const auto cp =
              codec::decode_unicode_escape(event + 2, end, utf8.data());
          if (!cp.next) return nullptr;
          saved += static_cast<std::size_t>((cp.next - event) -
                                            (cp.dst - utf8.data()));
          p = cp.next;
        } else {
          if (std::string_view(R"("\/bfnrt)").find(event[1]) ==
              std::string_view::npos)
            return nullptr;
          ++saved;
          p = event + 2;
        }
      } else if (static_cast<unsigned char>(*event) < 0x20u)
        return nullptr;
    }
    p = std::max(limit, p);
  }
  return nullptr;
}
#endif

// A bounded scan counts decoded bytes without constructing the string.
// All SIMD loads are limited to the caller's span, including its last byte.
inline auto inspect_string(const char* body, const char* end,
                           std::uint32_t& length, std::uint8_t& hint) noexcept
    -> const char* {
  namespace codec = ::hosq::detail::string_codec;
  const char* p = body;
  std::size_t saved = 0;
  hint = 0;
  while (p != end) {
    const auto room = static_cast<std::size_t>(end - p);
    const auto ascii = codec::find_plain_prefix_simd<true>(p, room);
    p += ascii;
    if (p != end && static_cast<unsigned char>(*p) >= 0x80) {
      const auto count = codec::find_plain_utf8_prefix_simd(p, room - ascii);
      if (!codec::valid_string_tail({p, count})) return nullptr;
      p += count;
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
      if (p != end && *p == '\\') {
        hint = ::hosq::detail::kDomDeferredString;
        return inspect_escaped_string(p, end, body, saved, length);
      }
#endif
    }
    if (p == end) break;
    if (*p == '"') {
      auto size = static_cast<std::size_t>(p - body) - saved;
      if (!std::in_range<std::uint32_t>(size)) return nullptr;
      length = static_cast<std::uint32_t>(size);
      return p + 1;
    }
    if (*p == 0x7f) {
      ++p;
      continue;
    }
    if (*p != '\\' || end - p < 2) return nullptr;
    if (p[1] == 'u') {
      std::array<char, 4> utf8{};
      const auto cp = codec::decode_unicode_escape(p + 2, end, utf8.data());
      if (cp.next == nullptr) return nullptr;
      saved += static_cast<std::size_t>((cp.next - p) - (cp.dst - utf8.data()));
      p = cp.next;
    } else {
      if (std::string_view(R"("\/bfnrt)").find(p[1]) == std::string_view::npos)
        return nullptr;
      ++saved;
      p += 2;
    }
    hint = ::hosq::detail::kDomDeferredString;
  }
  return nullptr;
}

// The parser already validated each escape and the exact output length.
// memmove also supports decoding into the original, overlapping range.
template <bool Separate = false>
inline void restore_string(const char* src, const char* end, char* dst,
                           std::size_t size) noexcept {
  char* const finish = dst + size;
  while (dst != finish) {
    const auto left = static_cast<std::size_t>(finish - dst);
    std::size_t run{};
#if defined(__aarch64__) && defined(__ARM_NEON) && defined(__AARCH64EL__)
    if (Separate && left >= 16) {
      const auto block = vld1q_u8(::hosq::detail::byte_data(src));
      const auto match = vceqq_u8(block, vdupq_n_u8('\\'));
      // Source and destination are disjoint. Bytes past an escape are
      // overwritten by the next iteration, within the decoded output size.
      vst1q_u8(::hosq::detail::byte_data(dst), block);
      const auto pairs = vshrn_n_u16(vreinterpretq_u16_u8(match), 4);
      const auto mask = vget_lane_u64(vreinterpret_u64_u8(pairs), 0);
      if (mask == 0) {
        src += 16;
        dst += 16;
        continue;
      }
      run = static_cast<std::size_t>(std::countr_zero(mask)) / 4;
    } else
#endif
    {
      const auto* slash = static_cast<const char*>(std::memchr(src, '\\', left));
      run = slash ? static_cast<std::size_t>(slash - src) : left;
      std::memmove(dst, src, run);
      if (!slash) break;
    }
    dst += run;
    src += run;
    const auto escaped = src[1];
    src += 2;
    if (escaped == 'u') {
      const auto cp =
          ::hosq::detail::string_codec::decode_unicode_escape(src, end, dst);
      src = cp.next;
      dst = cp.dst;
    } else {
      switch (escaped) {
        case 'b':
          *dst++ = '\b';
          break;
        case 'f':
          *dst++ = '\f';
          break;
        case 'n':
          *dst++ = '\n';
          break;
        case 'r':
          *dst++ = '\r';
          break;
        case 't':
          *dst++ = '\t';
          break;
        default:
          *dst++ = escaped;
          break;
      }
    }
  }
}

// The opening quote is outside every exposed string view. Reuse it as the
// decoded marker, even when the first decoded character is a NUL.
inline void materialize_string(const char* body, const char* end, char* dst,
                               std::size_t size) noexcept {
  if (body[-1] != 0) {
    if (dst == body) {
      restore_string(body, end, dst, size);
      dst[-1] = 0;
    } else {
      restore_string<true>(body, end, dst, size);
    }
  } else if (dst != body) {
    std::memcpy(dst, body, size);
  }
}

// A map's escaped keys need semantic comparison even before the parse has
// committed. Keep only those spellings in scratch storage, scoped to the map.
struct BorrowedKeys {
  std::array<std::string_view, 8> small{};
  std::size_t used = 0;
  std::unordered_set<std::string_view> large;
  std::list<std::string> decoded;

  auto insert(const ::hosq::detail::DomData& data, std::uint32_t index) -> bool {
    const auto& n = data.nodes[index];
    const auto bytes = data.bytes();
    const auto* first = bytes.data() + n.offset();
    std::string_view key{first, n.count};
    if (n.aux == ::hosq::detail::kDomDeferredString) {
      auto& text = decoded.emplace_back(n.count, '\0');
      restore_string<true>(first, bytes.data() + bytes.size(), text.data(),
                           n.count);
      key = text;
    }
    if (used < small.size()) {
      for (std::size_t i = 0; i < used; ++i)
        if (small[i] == key) return false;
      small[used++] = key;
      return true;
    }
    if (large.empty()) large.insert(small.begin(), small.end());
    return large.insert(key).second;
  }
};

template <class Reader, bool Borrowed = false>
struct DirectJsonDomParser {
  using Node = ::hosq::detail::DomNode;
  static constexpr std::uint32_t kNone = ::hosq::detail::kDomNullIdx;

  ::hosq::detail::DomData* data{};
  char* base{};
  const char* end{};
  std::size_t max_depth{};

  std::uint32_t node_count = 0;

  struct LargeHash {
    std::uint32_t mask = 0;
    std::vector<std::uint32_t> tab;
  };

  static constexpr std::uint32_t kInlineLargeId = 0;
  static constexpr std::uint32_t kInlineLargeCap = 256;
  static constexpr std::uint32_t kInlineLargeMask = kInlineLargeCap - 1;

  struct UninitLargeTab {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    std::array<std::uint32_t, kInlineLargeCap> slots;

    // init_large_key_table fills every slot on first use. A user-provided
    // constructor avoids zeroing 1 KiB on every parse of a small document.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init,modernize-use-equals-default)
    UninitLargeTab() noexcept {}
  };

  std::vector<LargeHash> large_hashes{};
  // Tables are leased in nesting order. A sibling can reuse a closed
  // object's table, but its parent's keys must survive the whole subtree.
  std::uint32_t active_hashes = 0;
  bool inline_large_in_use = false;
  UninitLargeTab inline_large_tab{};

  struct Frame {
    std::uint32_t container_idx;
    std::uint32_t last_idx;
    std::uint32_t count;
    std::uint32_t large_hash_id;  // kNone if <= 8 keys
    std::uint64_t bloom;
    std::array<std::uint32_t, 8> small_idx;
  };

  static constexpr std::array<double, 16> kPow10 = {
      1e0, 1e1, 1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
      1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
  };

  struct NodeSlab {
    Node* nodes;
    std::uint32_t capacity;
  };

  [[gnu::noinline]] auto grow_nodes_slab(std::uint32_t node_count_local)
      -> NodeSlab {
    data->nodes.set_size_unchecked(node_count_local);
    data->nodes.grow(static_cast<std::size_t>(node_count_local) + 2);
    Node* nodes = data->nodes.data();
    return {nodes, static_cast<std::uint32_t>(data->nodes.capacity())};
  }

  HOSQ_ALWAYS_INLINE auto has_bytes(const char* p, std::size_t n) const noexcept
      -> bool {
    if constexpr (Borrowed) return std::cmp_greater_equal(end - p, n);
    return true;
  }

  HOSQ_ALWAYS_INLINE auto peek(const char* p) const noexcept -> char {
    if constexpr (Borrowed) {
      if (p == end) return 0;
    }
    return *p;
  }

  HOSQ_ALWAYS_INLINE auto skip_ws_ptr(char* cur) const noexcept -> char* {
    while (static_cast<unsigned char>(peek(cur)) <= ' ') {
      if (peek(cur) == '\n') {
        ++cur;
        if (has_bytes(cur, 4)) {
          std::uint32_t spaces{};
          std::memcpy(&spaces, cur, 4);
          if (spaces == 0x20202020u) {
            cur += 4;
            if (has_bytes(cur, 4)) {
              std::memcpy(&spaces, cur, 4);
              if (spaces == 0x20202020u) cur += 4;
            }
          }
        }
      } else if (peek(cur) == ' ' || peek(cur) == '\t' || peek(cur) == '\r')
        ++cur;
      else
        break;
    }
    return cur;
  }

  static HOSQ_ALWAYS_INLINE auto is_utf8_seq3_le(std::uint32_t u) noexcept
      -> bool {
    if ((u & 0x00c0c0f0u) != 0x008080e0u) return false;
    const std::uint32_t req = u & 0x0000200fu;
    return req != 0u && req != 0x0000200du;
  }

  HOSQ_ALWAYS_INLINE static auto find_special_16(const char* s) noexcept
      -> std::size_t {
#if defined(__aarch64__) && defined(__AARCH64EL__)
    // Start in scalar registers for short strings. The arena has 16 bytes
    // of padding, so both loads are safe even at the end of the document.
    auto scan = [](const char* pos) noexcept -> std::uint64_t {
      std::uint64_t word{};
      std::memcpy(&word, pos, sizeof(word));
      constexpr std::uint64_t ones = 0x0101010101010101ULL;
      // For printable ASCII, both range checks keep the high bit clear.
      // A carry or borrow can affect later bytes only after a match, so
      // the first flagged byte in little-endian order is exact.
      const auto outside = (word - 0x20 * ones) | (word + ones);
      const auto quote = (word ^ ('"' * ones)) - ones;
      const auto backslash = (word ^ ('\\' * ones)) - ones;
      return (outside | quote | backslash) & (0x80 * ones);
    };
    const auto first = scan(s);
    if (first != 0) return static_cast<std::size_t>(std::countr_zero(first)) / 8;
    return 8 + static_cast<std::size_t>(std::countr_zero(scan(s + 8))) / 8;
#else
    namespace codec = ::hosq::detail::string_codec;
    const auto flags = codec::scan_plain_block(s);
    return std::min<std::size_t>(16, codec::first_special_byte(flags));
#endif
  }

  HOSQ_COLD_NOINLINE auto init_large_key_table(const Node* nodes, Frame& f)
      -> void {
    if (!inline_large_in_use) {
      f.large_hash_id = kInlineLargeId;
      inline_large_in_use = true;
      std::memset(inline_large_tab.slots.data(), 0xff,
                  sizeof(inline_large_tab.slots));
      for (std::uint32_t i = 0; i < 8; ++i) {
        const auto& n = nodes[f.small_idx[i]];
        std::uint32_t slot =
            fast_key_hash(base + n.offset(), n.count) & kInlineLargeMask;
        while (inline_large_tab.slots[slot] != kNone)
          slot = (slot + 1) & kInlineLargeMask;
        inline_large_tab.slots[slot] = f.small_idx[i];
      }
      return;
    }
    const std::uint32_t heap_idx = active_hashes++;
    f.large_hash_id = heap_idx + 1;
    if (heap_idx == large_hashes.size()) large_hashes.emplace_back();
    auto& lh = large_hashes[heap_idx];
    constexpr std::uint32_t kInitCap = 256;
    lh.mask = kInitCap - 1;
    lh.tab.assign(kInitCap, kNone);
    for (std::uint32_t i = 0; i < 8; ++i) {
      const auto& n = nodes[f.small_idx[i]];
      std::uint32_t slot = fast_key_hash(base + n.offset(), n.count) & lh.mask;
      while (lh.tab[slot] != kNone) slot = (slot + 1) & lh.mask;
      lh.tab[slot] = f.small_idx[i];
    }
  }

  HOSQ_COLD_NOINLINE auto insert_large_key(const Node* nodes, Frame& f,
                                           std::uint32_t key_idx,
                                           std::uint32_t k_off,
                                           std::uint32_t k_len) -> bool {
    if (f.large_hash_id == kNone) init_large_key_table(nodes, f);
    if (f.large_hash_id == kInlineLargeId) {
      if (f.count * 2 < kInlineLargeCap) {
        std::uint32_t slot =
            fast_key_hash(base + k_off, k_len) & kInlineLargeMask;
        for (;;) {
          const std::uint32_t existing = inline_large_tab.slots[slot];
          if (existing == kNone) {
            inline_large_tab.slots[slot] = key_idx;
            return true;
          }
          const auto& n = nodes[existing];
          if (n.count == k_len &&
              (k_len == 0 ||
               std::memcmp(base + n.offset(), base + k_off, k_len) == 0))
            return false;
          slot = (slot + 1) & kInlineLargeMask;
        }
      }
      // Spill inline table to heap table of size 512.
      const std::uint32_t heap_idx = active_hashes++;
      f.large_hash_id = heap_idx + 1;
      inline_large_in_use = false;
      if (heap_idx == large_hashes.size()) large_hashes.emplace_back();
      auto& lh = large_hashes[heap_idx];
      constexpr std::uint32_t kSpillCap = kInlineLargeCap * 2;
      lh.mask = kSpillCap - 1;
      lh.tab.assign(kSpillCap, kNone);
      for (const std::uint32_t idx : inline_large_tab.slots) {
        if (idx == kNone) continue;
        const auto& n = nodes[idx];
        std::uint32_t slot = fast_key_hash(base + n.offset(), n.count) & lh.mask;
        while (lh.tab[slot] != kNone) slot = (slot + 1) & lh.mask;
        lh.tab[slot] = idx;
      }
    }
    auto& lh = large_hashes[f.large_hash_id - 1];
    if (f.count * 2 >= lh.mask + 1) {
      const std::uint32_t new_cap = (lh.mask + 1) * 2;
      const std::uint32_t new_mask = new_cap - 1;
      std::vector<std::uint32_t> next_tab(new_cap, kNone);
      for (const std::uint32_t idx : lh.tab) {
        if (idx == kNone) continue;
        const auto& n = nodes[idx];
        std::uint32_t slot =
            fast_key_hash(base + n.offset(), n.count) & new_mask;
        while (next_tab[slot] != kNone) slot = (slot + 1) & new_mask;
        next_tab[slot] = idx;
      }
      lh.tab = std::move(next_tab);
      lh.mask = new_mask;
    }
    std::uint32_t* tab = lh.tab.data();
    std::uint32_t slot = fast_key_hash(base + k_off, k_len) & lh.mask;
    for (;;) {
      const std::uint32_t existing = tab[slot];
      if (existing == kNone) {
        tab[slot] = key_idx;
        return true;
      }
      const auto& n = nodes[existing];
      if (n.count == k_len &&
          (k_len == 0 ||
           std::memcmp(base + n.offset(), base + k_off, k_len) == 0))
        return false;
      slot = (slot + 1) & lh.mask;
    }
  }

  // Each byte must be in ['0', '9']. Combine adjacent digits in parallel.
  static HOSQ_ALWAYS_INLINE auto read_four_digits(std::uint32_t bytes,
                                                  std::uint32_t& value) -> bool {
    if ((((bytes + 0x46464646u) | (bytes - 0x30303030u)) & 0x80808080u) != 0)
      return false;
    const auto digits = bytes & 0x0f0f0f0fu;
    const auto pairs = (digits * 10 + (digits >> 8)) & 0x00ff00ffu;
    value = (pairs & 255) * 100 + (pairs >> 16);
    return true;
  }

#if HOSQ_USE_FAST_FLOAT
  // The first eight fractional digits are already validated. Accumulate at
  // most 19 decimal digits, so the significand fits in uint64_t. Exponents,
  // longer inputs and ambiguous rounding go through the full parser.
  HOSQ_ALWAYS_INLINE auto long_fraction(const char*& p, bool negative,
                                        std::uint64_t integer,
                                        std::uint64_t block,
                                        double& value) const noexcept -> bool {
    // Leave room for every possible eight-digit suffix.
    constexpr auto group_limit =
        (std::numeric_limits<std::uint64_t>::max() - 99999999ULL) / 100000000ULL;
    if (integer > group_limit) return false;
    std::uint64_t sig =
        integer * 100000000ULL + fast_float::parse_eight_digits_unrolled(block);
    const char* const first = p;
    p += 8;
    if constexpr (std::endian::native == std::endian::little) {
      if (sig <= group_limit && has_bytes(p, 8)) {
        std::uint64_t word2{};
        std::memcpy(&word2, p, sizeof(word2));
        constexpr auto lanes = std::uint64_t{0x0101010101010101ULL};
        const auto stop2 =
            ((word2 - lanes * '0') | (word2 + lanes * 0x46)) & (lanes * 0x80);
        if (stop2 == 0) {
          sig = sig * 100000000ULL +
                fast_float::parse_eight_digits_unrolled(word2);
          p += 8;
        } else {
          const auto n2 = static_cast<unsigned>(std::countr_zero(stop2)) / 8;
          if (n2 > 0) {
            sig = sig * kPow10U64[n2] + swar_digits(word2, n2);
            p += n2;
          }
          if (*p == 'e' || *p == 'E') return false;
          const auto rounded =
              fast_float::compute_float<fast_float::binary_format<double>>(
                  first - p, sig);
          if (rounded.power2 < 0) return false;
          fast_float::to_float(negative, rounded, value);
          return true;
        }
      }
    } else if (sig <= group_limit && has_bytes(p, 8)) {
      const auto tail = fast_float::read8_to_u64(p);
      if (fast_float::is_made_of_eight_digits_fast(tail)) {
        sig = sig * 100000000ULL + fast_float::parse_eight_digits_unrolled(tail);
        p += 8;
      }
    }
    while (static_cast<unsigned char>(*p) - '0' <= 9u) {
      if (sig >= 1000000000000000000ULL) return false;
      sig = sig * 10 + static_cast<unsigned>(*p - '0');
      ++p;
    }
    if (*p == 'e' || *p == 'E') return false;
    const auto rounded =
        fast_float::compute_float<fast_float::binary_format<double>>(first - p,
                                                                     sig);
    if (rounded.power2 < 0) return false;
    fast_float::to_float(negative, rounded, value);
    return true;
  }
#endif

  // Decode compact decimals as integer millionths. Both division operands are
  // exactly representable in binary64. The caller has checked round-to-nearest.
  HOSQ_ALWAYS_INLINE auto read_short_decimal(char*& cursor, Node& node,
                                             std::uint32_t next,
                                             char close = ']') const noexcept
      -> bool {
    if constexpr (std::endian::native != std::endian::little) return false;
    // Optional sign, three integral digits, point, six digits, delimiter.
    if (!has_bytes(cursor, 12)) return false;
    char* p = cursor;
    const bool negative = *p == '-';
    p += negative;
    unsigned whole = static_cast<unsigned char>(*p++) - '0';
    if (whole > 9) return false;
    if (*p != '.') {
      if (whole == 0) return false;
      for (unsigned places = 1; places < 3 && *p != '.'; ++places) {
        const unsigned digit = static_cast<unsigned char>(*p++) - '0';
        if (digit > 9) return false;
        whole = whole * 10 + digit;
      }
      if (*p != '.') return false;
    }
    ++p;
    std::uint32_t bytes{};
    std::memcpy(&bytes, p, sizeof(bytes));
    std::uint32_t fraction{};
    if (read_four_digits(bytes, fraction)) {
      p += 4;
      const unsigned fifth = static_cast<unsigned char>(p[0]) - '0';
      const unsigned sixth = static_cast<unsigned char>(p[1]) - '0';
      fraction *= 100;
      if (fifth < 10) {
        fraction += fifth * 10;
        ++p;
        if (sixth < 10) {
          fraction += sixth;
          ++p;
        }
      }
    } else {
      for (unsigned scale = 100000; scale >= 1000; scale /= 10) {
        const unsigned digit = static_cast<unsigned char>(*p) - '0';
        if (digit > 9) {
          if (scale == 100000) return false;
          break;
        }
        fraction += digit * scale;
        ++p;
      }
    }
    if (*p != ',' && *p != close) return false;
    const auto millionths = whole * 1000000 + fraction;
    const double value = static_cast<double>(millionths) / 1000000.0;
    node = Node{.kind = DomKind::Double,
                .aux = static_cast<std::uint8_t>(millionths >= 1000),
                .next_sibling = next};
    node.set_bits(std::bit_cast<std::uint64_t>(negative ? -value : value));
    cursor = p;
    return true;
  }

  // A small homogeneous array can be emitted without saving the parent frame.
  // Probe at most four unused node slots so a mixed or long array has bounded
  // fallback cost. Commit the cursor and node count only on the closing ']'.
  HOSQ_ALWAYS_INLINE auto read_short_decimal_array(
      char*& cursor, Node* nodes, std::uint32_t& count,
      std::uint32_t capacity) const noexcept -> bool {
    const auto first = count + 1;
    const auto limit = first + std::min(capacity - first, std::uint32_t{4});
    char* p = cursor + 1;
    for (auto index = first; index < limit; ++index) {
      if (!read_short_decimal(p, nodes[index], index + 1)) return false;
      if (*p++ == ']') {
        nodes[count] = Node{.kind = DomKind::Array,
                            .next_sibling = index + 1,
                            .count = index - first + 1};
        nodes[count].set_children(first, index);
        nodes[index].next_sibling = kNone;
        count = index + 1;
        cursor = p;
        return true;
      }
    }
    return false;
  }

  struct RecordMember {
    std::uint64_t prefix{}, suffix{};
    std::uint64_t mask{};
    unsigned length{}, key_len{}, tail{};
    DomKind kind{};
    DomKind elem_kind{};
    std::uint8_t hint{};

    [[nodiscard]] HOSQ_ALWAYS_INLINE auto matches(
        const char* wire) const noexcept -> bool {
      std::uint64_t lo{}, hi{};
      std::memcpy(&lo, wire, 8);
      std::memcpy(&hi, wire + tail, 8);
      return (((lo ^ prefix) | (hi ^ suffix)) & mask) == 0;
    }
  };

  // Derive member order from a complete, duplicate-checked object. Match
  // the entire wire spelling (including quote, colon, and optional space)
  // on each new row.
  auto record_members(const Node* nodes, std::uint32_t root,
                      std::array<RecordMember, 8>& members,
                      bool& all_scalar) const -> unsigned {
    if constexpr (std::endian::native != std::endian::little) return 0;
    const auto size = nodes[root].count;
    if (size == 0 || size > members.size()) return 0;
    all_scalar = true;
    std::uint32_t k_idx = ::hosq::detail::dom_first_child(nodes[root]);
    for (unsigned i = 0; i < size; ++i) {
      if (k_idx == kNone) return 0;
      const auto& key = nodes[k_idx];
      const std::uint32_t v_idx = key.next_sibling;
      if (v_idx == kNone) return 0;
      const auto& val = nodes[v_idx];
      const auto kind = val.kind;
      if (key.kind != DomKind::String ||
          (Borrowed ? key.aux != 0
                    : key.aux != ::hosq::detail::kDomPlainJsonString) ||
          (kind != DomKind::String && kind != DomKind::Double &&
           kind != DomKind::Int64 && kind != DomKind::Uint64 &&
           kind != DomKind::Bool && kind != DomKind::Null &&
           kind != DomKind::Array))
        return 0;
      if (kind == DomKind::Array) {
        all_scalar = false;
        if (val.count > 0) {
          const auto ek = nodes[::hosq::detail::dom_first_child(val)].kind;
          if (ek == DomKind::Array) return 0;
        }
      }
      if (kind == DomKind::String && val.count > 64) return 0;
      const char* wire = base + key.offset() - 1;
      if (key.count == 0 || key.count > 12 || !has_bytes(wire, 16) ||
          wire[0] != '"' || wire[key.count + 1] != '"' ||
          wire[key.count + 2] != ':')
        return 0;
      unsigned len = key.count + 3;
      if (wire[len] == ' ') ++len;
      auto& m = members[i];
      m.kind = kind;
      m.elem_kind = (kind == DomKind::Array && val.count > 0)
                        ? nodes[::hosq::detail::dom_first_child(val)].kind
                        : DomKind::Null;
      m.hint = key.aux;
      m.key_len = key.count;
      m.length = len;
      m.tail = len > 8 ? len - 8 : 0;
      m.mask = len >= 8 ? ~std::uint64_t{} : (std::uint64_t{1} << (8 * len)) - 1;
      std::memcpy(&m.prefix, wire, 8);
      std::memcpy(&m.suffix, wire + m.tail, 8);
      m.prefix &= m.mask;
      m.suffix &= m.mask;
      k_idx = val.next_sibling;
    }
    return size;
  }

  static constexpr std::array<std::uint64_t, 9> kPow10U64 = {
      1ULL,      10ULL,      100ULL,      1000ULL,      10000ULL,
      100000ULL, 1000000ULL, 10000000ULL, 100000000ULL,
  };

  static HOSQ_ALWAYS_INLINE auto swar_digits(std::uint64_t word,
                                             unsigned n) noexcept
      -> std::uint64_t {
    constexpr auto lanes = std::uint64_t{0x0101010101010101ULL};
    const auto right_aligned = (word & (lanes * 15)) << ((8 - n) * 8);
    const auto pairs =
        (right_aligned * 10 + (right_aligned >> 8)) & 0x00ff00ff00ff00ffULL;
    const auto quads = (pairs * 100 + (pairs >> 16)) & 0x0000ffff0000ffffULL;
    return (quads & 0xffff) * 10000 + (quads >> 32);
  }

  // Right-align up to eight ASCII digits, then reduce adjacent decimal
  // pairs in parallel. Handles 1..19 digit signed/unsigned 64-bit integers.
  HOSQ_ALWAYS_INLINE auto record_integer(char*& cur, Node& node,
                                         std::uint32_t next) const -> bool {
    const bool negative = peek(cur) == '-';
    const char* digits = cur + negative;
    if (!has_bytes(digits, 9)) return false;
    std::uint64_t word{};
    std::memcpy(&word, digits, sizeof(word));
    constexpr auto lanes = std::uint64_t{0x0101010101010101ULL};
    const auto stop =
        ((word - lanes * '0') | (word + lanes * 0x46)) & (lanes * 0x80);
    if (stop != 0) {
      const auto n = static_cast<unsigned>(std::countr_zero(stop)) / 8;
      if (n == 0 || (n > 1 && *digits == '0')) return false;
      const auto value = swar_digits(word, n);
      node = Node{.kind = DomKind::Int64, .next_sibling = next};
      node.set_bits(negative ? 0ULL - value : value);
      cur += n + negative;
      return true;
    }
    if (*digits == '0') return false;
    std::uint64_t value = swar_digits(word, 8);
    const char* p = digits + 8;
    if (has_bytes(p, 8)) {
      std::uint64_t word2{};
      std::memcpy(&word2, p, sizeof(word2));
      const auto stop2 =
          ((word2 - lanes * '0') | (word2 + lanes * 0x46)) & (lanes * 0x80);
      const auto n2 =
          stop2 != 0 ? static_cast<unsigned>(std::countr_zero(stop2)) / 8 : 8U;
      if (n2 > 0) {
        value = value * kPow10U64[n2] + swar_digits(word2, n2);
        p += n2;
      }
      if (n2 == 8) {
        unsigned extra = 0;
        while (extra < 3 && p < end) {
          const unsigned d = static_cast<unsigned char>(*p) - '0';
          if (d > 9) break;
          if (extra == 2 &&
              value > (std::numeric_limits<std::uint64_t>::max() - d) / 10)
            return false;
          value = value * 10 + d;
          ++p;
          ++extra;
        }
        if (p < end && static_cast<unsigned char>(*p) - '0' <= 9u) return false;
      }
    }
    if (negative) {
      if (value >
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) +
              1ULL)
        return false;
      node = Node{.kind = DomKind::Int64, .next_sibling = next};
      node.set_bits(0ULL - value);
    } else {
      const auto kind = value <= static_cast<std::uint64_t>(
                                     std::numeric_limits<std::int64_t>::max())
                            ? DomKind::Int64
                            : DomKind::Uint64;
      node = Node{.kind = kind, .next_sibling = next};
      node.set_bits(value);
    }
    cur = base + (p - base);
    return true;
  }

  HOSQ_ALWAYS_INLINE auto record_string(char*& cur, Node& node,
                                        std::uint32_t sibling,
                                        bool& mutated) const -> bool {
    if (peek(cur) != '"') return false;
    char* const body = cur + 1;
    std::uint32_t length{};
    std::uint8_t hint{};
    if constexpr (Borrowed) {
      const char* next = body;
      if (has_bytes(body, 16)) next += find_special_16(body);
      if (next != end && *next == '"') {
        length = static_cast<std::uint32_t>(next - body);
        hint = 0;
        ++next;
      } else {
        next = inspect_string(body, end, length, hint);
        if (!next) return false;
      }
      node = Node{.kind = DomKind::String,
                  .aux = hint,
                  .next_sibling = sibling,
                  .count = length,
                  .index = static_cast<std::uint32_t>(body - base)};
      cur = base + (next - base);
      return true;
    }
    auto plain = find_special_16(body);
    if (plain == 16) [[unlikely]] {
      plain += ::hosq::detail::string_codec::find_plain_prefix_simd<false>(
          body + 16, static_cast<std::size_t>(end - (body + 16)));
    }
    char* q = body + plain;
    if (*q == '"') [[likely]] {
      length = static_cast<std::uint32_t>(plain);
      hint = ::hosq::detail::kDomPlainJsonString;
      cur = q + 1;
    } else {
      hint = 0;
      if (*q == '\\') mutated = true;
      if (!finish_string_in_place(body, q, end, length, cur, hint)) return false;
    }
    node = Node{.kind = DomKind::String,
                .aux = hint,
                .next_sibling = sibling,
                .count = length,
                .index = static_cast<std::uint32_t>(body - base)};
    return true;
  }

  HOSQ_ALWAYS_INLINE auto record_double(char*& wire, Node& value,
                                        std::uint32_t next, char close) const
      -> bool {
    const auto slow_real = [&]() -> bool {
      double d{};
      const char* parsed_end = nullptr;
      if (Reader::try_read_binary64(wire, end, d, parsed_end)) {
        value = Node{.kind = DomKind::Double, .next_sibling = next};
        value.set_bits(std::bit_cast<std::uint64_t>(d));
        wire = base + (parsed_end - base);
        return true;
      }
      return false;
    };
    const char* p = wire;
    const bool neg = peek(p) == '-';
    p += neg;
    const unsigned first = static_cast<unsigned char>(peek(p)) - '0';
    if (first > 9u) return false;
    std::uint64_t integer = first;
    std::size_t digits = 1;
    ++p;
    if (first == 0) {
      if (static_cast<unsigned char>(*p) - '0' <= 9u) return false;
    } else {
      while (digits < 15 && static_cast<unsigned char>(*p) - '0' <= 9u) {
        integer = integer * 10 + static_cast<unsigned>(*p - '0');
        ++digits;
        ++p;
      }
    }
    if (*p == '.' && digits < 15) [[likely]] {
      const char* frac = p + 1;
#if HOSQ_USE_FAST_FLOAT
      if (has_bytes(frac, 8)) {
        const auto block = fast_float::read8_to_u64(frac);
        if (fast_float::is_made_of_eight_digits_fast(block)) {
          double d{};
          if (long_fraction(frac, neg, integer, block, d)) {
            value = Node{.kind = DomKind::Double, .next_sibling = next};
            value.set_bits(std::bit_cast<std::uint64_t>(d));
            wire = base + (frac - base);
            return true;
          }
          return slow_real();
        }
      }
#endif
      const unsigned f0 = static_cast<unsigned char>(*frac) - '0';
      if (f0 > 9u) return false;
      std::uint64_t sig = integer * 10 + f0;
      std::size_t flen = 1;
      const char* r = frac + 1;
      while (digits + flen < 15) {
        const unsigned d = static_cast<unsigned char>(*r) - '0';
        if (d > 9u) break;
        sig = sig * 10 + d;
        ++flen;
        ++r;
      }
      if (*r != 'e' && *r != 'E' && static_cast<unsigned char>(*r) - '0' > 9u)
          [[likely]] {
        double d = static_cast<double>(sig) / kPow10[flen];
        if (neg) d = -d;
        const bool exact_millionths =
            flen <= 6 && integer < 4294 && std::abs(d) >= 0.001;
        value = Node{.kind = DomKind::Double,
                     .aux = static_cast<std::uint8_t>(exact_millionths),
                     .next_sibling = next};
        value.set_bits(std::bit_cast<std::uint64_t>(d));
        wire = base + (r - base);
        return true;
      }
    }
    if (*p != '.' && *p != 'e' && *p != 'E') return false;
    (void)close;
    return slow_real();
  }

  auto record_literal(char*& cursor, Node& node, std::uint32_t next,
                      DomKind kind) const -> bool {
    const bool is_true = peek(cursor) == 't';
    const std::string_view literal = kind == DomKind::Null ? "null"
                                     : is_true             ? "true"
                                                           : "false";
    if (!has_bytes(cursor, literal.size()) ||
        std::memcmp(cursor, literal.data(), literal.size()) != 0)
      return false;
    node = Node{.kind = kind,
                .aux = static_cast<std::uint8_t>(is_true),
                .next_sibling = next,
                .index = 0};
    cursor += literal.size();
    return true;
  }

  HOSQ_ALWAYS_INLINE auto record_array(char*& wire, Node*& nodes,
                                       std::uint32_t& pos,
                                       std::uint32_t& capacity,
                                       DomKind& elem_kind, bool& mutated)
      -> bool {
    if (peek(wire) != '[') return false;
    const std::uint32_t arr_idx = pos++;
    char* p = wire + 1;
    if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_ws_ptr(p);
    if (peek(p) == ']') {
      nodes[arr_idx] =
          Node{.kind = DomKind::Array, .next_sibling = pos, .count = 0};
      nodes[arr_idx].set_children(kNone, kNone);
      wire = p + 1;
      return true;
    }
    DomKind kind = elem_kind;
    if (kind == DomKind::Null) {
      const char c = peek(p);
      if (c == '"')
        kind = DomKind::String;
      else if (c == '-' || static_cast<unsigned char>(c - '0') <= 9u) {
        // Peek ahead past digits to distinguish Int64 vs Double.
        const char* q = p + (c == '-');
        while (q < end && static_cast<unsigned char>(*q - '0') <= 9u) ++q;
        kind = (q < end && (*q == '.' || *q == 'e' || *q == 'E'))
                   ? DomKind::Double
                   : DomKind::Int64;
      } else {
        return false;
      }
      elem_kind = kind;
    }
    const std::uint32_t first = pos;
    std::uint32_t elem_count = 0;
    for (;;) {
      if (pos >= capacity) [[unlikely]] {
        const auto slab = grow_nodes_slab(pos);
        nodes = slab.nodes;
        capacity = slab.capacity;
      }
      const std::uint32_t idx = pos;
      bool ok = false;
      if (kind == DomKind::Int64 || kind == DomKind::Uint64) {
        ok = record_integer(p, nodes[idx], idx + 1);
      } else if (kind == DomKind::Double) {
        ok = record_double(p, nodes[idx], idx + 1, ']');
      } else if (kind == DomKind::String) {
        ok = record_string(p, nodes[idx], idx + 1, mutated);
      } else {
        return false;
      }
      if (!ok) return false;
      ++pos;
      ++elem_count;
      if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_ws_ptr(p);
      if (peek(p) == ',') {
        ++p;
        if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_ws_ptr(p);
        continue;
      }
      if (peek(p) != ']') return false;
      nodes[pos - 1].next_sibling = kNone;
      nodes[arr_idx] =
          Node{.kind = DomKind::Array, .next_sibling = pos, .count = elem_count};
      nodes[arr_idx].set_children(first, pos - 1);
      wire = p + 1;
      return true;
    }
  }

  HOSQ_ALWAYS_INLINE auto read_record_field(char*& wire, Node*& nodes,
                                            std::uint32_t& pos,
                                            std::uint32_t& capacity,
                                            RecordMember& member, bool& mutated)
      -> bool {
    if (!member.matches(wire)) return false;
    if (capacity - pos < 2) [[unlikely]] {
      const auto slab = grow_nodes_slab(pos);
      nodes = slab.nodes;
      capacity = slab.capacity;
    }
    const std::uint32_t key_idx = pos;
    const std::uint32_t val_idx = pos + 1;
    nodes[key_idx] = Node{.kind = DomKind::String,
                          .aux = member.hint,
                          .next_sibling = val_idx,
                          .count = member.key_len,
                          .index = static_cast<std::uint32_t>(wire + 1 - base)};
    wire += member.length;
    if (member.kind == DomKind::Array) {
      pos = val_idx;
      return record_array(wire, nodes, pos, capacity, member.elem_kind, mutated);
    }
    pos = val_idx + 1;
    auto& value = nodes[val_idx];
    const auto next = pos;
    if (member.kind == DomKind::String) {
      if (record_string(wire, value, next, mutated)) return true;
      return peek(wire) == 'n' &&
             record_literal(wire, value, next, DomKind::Null);
    }
    if (member.kind == DomKind::Double) {
      if (record_double(wire, value, next, '}')) return true;
      return peek(wire) == 'n' &&
             record_literal(wire, value, next, DomKind::Null);
    }
    if (member.kind == DomKind::Int64 || member.kind == DomKind::Uint64) {
      if (record_integer(wire, value, next)) return true;
      return peek(wire) == 'n' &&
             record_literal(wire, value, next, DomKind::Null);
    }
    if (member.kind == DomKind::Bool) {
      if (record_literal(wire, value, next, DomKind::Bool)) return true;
      return peek(wire) == 'n' &&
             record_literal(wire, value, next, DomKind::Null);
    }
    // Template field was Null: accept null or learn its non-null scalar type.
    if (peek(wire) == 'n')
      return record_literal(wire, value, next, DomKind::Null);
    if (peek(wire) == '"') {
      if (!record_string(wire, value, next, mutated)) return false;
      member.kind = DomKind::String;
      return true;
    }
    if (peek(wire) == 't' || peek(wire) == 'f') {
      if (!record_literal(wire, value, next, DomKind::Bool)) return false;
      member.kind = DomKind::Bool;
      return true;
    }
    if (peek(wire) == '-' ||
        static_cast<unsigned char>(peek(wire) - '0') <= 9u) {
      auto* integer_end = wire;
      if (record_integer(integer_end, value, next) &&
          (peek(integer_end) == ',' || peek(integer_end) == '}' ||
           static_cast<unsigned char>(peek(integer_end)) <= ' ')) {
        wire = integer_end;
        member.kind = value.kind;
        return true;
      }
      if (record_double(wire, value, next, '}')) {
        member.kind = DomKind::Double;
        return true;
      }
    }
    return false;
  }

  static void finish_record(Node* nodes, std::uint32_t& count,
                            std::uint32_t& last, std::uint32_t row_end,
                            std::uint32_t last_val_idx, unsigned size) noexcept {
    last = count;
    count = row_end;
    nodes[last] =
        Node{.kind = DomKind::Object, .next_sibling = row_end, .count = size};
    nodes[last].set_children(last + 1, last_val_idx);
    nodes[last_val_idx].next_sibling = kNone;
  }

  static constexpr auto record_bucket(unsigned first, unsigned second) noexcept
      -> unsigned {
    return ((first * 5U) ^ second) & 31U;
  }

  // One bit per byte. Commas and braces in quoted strings are candidates too:
  // only the regular scalar decoder can confirm the end of a field.
  static auto record_delimiters(const char* block) noexcept -> std::uint64_t {
#if defined(__ARM_NEON) && defined(__AARCH64EL__)
    const auto bytes = vld4q_u8(::hosq::detail::byte_data(block));
    const auto match = [](uint8x16_t chars) -> uint8x16_t {
      return vorrq_u8(vceqq_u8(chars, vdupq_n_u8(',')),
                      vceqq_u8(chars, vdupq_n_u8('}')));
    };
    // Each lane covers four consecutive bytes. Duplicate its four bits into
    // both nibbles so SHRN packs even and odd lanes into a single byte.
    const auto low = vorrq_u8(vandq_u8(match(bytes.val[0]), vdupq_n_u8(0x11)),
                              vandq_u8(match(bytes.val[1]), vdupq_n_u8(0x22)));
    const auto high = vorrq_u8(vandq_u8(match(bytes.val[2]), vdupq_n_u8(0x44)),
                               vandq_u8(match(bytes.val[3]), vdupq_n_u8(0x88)));
    return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(
                             vreinterpretq_u16_u8(vorrq_u8(low, high)), 4)),
                         0);
#else
    std::uint64_t mask{};
    for (unsigned i = 0; i < 64; ++i)
      if (block[i] == ',' || block[i] == '}') mask |= std::uint64_t{1} << i;
    return mask;
#endif
  }

  // Lean scalar-only field decoder for compact fixed/permuted scalar rows.
  HOSQ_ALWAYS_INLINE auto read_scalar_field(char*& wire, Node* nodes,
                                            std::uint32_t index,
                                            const RecordMember& member) const
      -> bool {
    if (!member.matches(wire)) return false;
    nodes[index] = Node{.kind = DomKind::String,
                        .aux = member.hint,
                        .next_sibling = index + 1,
                        .count = member.key_len,
                        .index = static_cast<std::uint32_t>(wire + 1 - base)};
    wire += member.length;
    auto& value = nodes[index + 1];
    const auto next = index + 2;
    if (member.kind == DomKind::String) {
      if (peek(wire) != '"') return false;
      const char* body = wire + 1;
      const char* stop = body;
      std::uint32_t length{};
      std::uint8_t hint{};
      if (has_bytes(body, 16)) stop += find_special_16(body);
      if (stop != end && *stop == '"') {
        length = static_cast<std::uint32_t>(stop - body);
        hint = Borrowed ? 0 : ::hosq::detail::kDomPlainJsonString;
        ++stop;
      } else {
        stop = inspect_string(body, end, length, hint);
        if (!stop || (!Borrowed && hint != 0)) return false;
      }
      value = Node{.kind = DomKind::String,
                   .aux = hint,
                   .next_sibling = next,
                   .count = length,
                   .index = static_cast<std::uint32_t>(body - base)};
      wire = base + (stop - base);
      return true;
    }
    if (member.kind == DomKind::Double)
      return read_short_decimal(wire, value, next, '}');
    if (member.kind == DomKind::Int64 || member.kind == DomKind::Uint64)
      return record_integer(wire, value, next);
    return record_literal(wire, value, next, member.kind);
  }

  [[gnu::noinline]] auto read_permuted_records(char*& cursor, Node*& nodes,
                                               std::uint32_t& count,
                                               std::uint32_t& capacity,
                                               std::uint32_t& last,
                                               const RecordMember* members,
                                               unsigned size) -> unsigned {
    std::array<unsigned, 32> buckets{};
    for (unsigned i = 0; i < size; ++i) {
      const auto prefix = static_cast<unsigned>(members[i].prefix);
      buckets[record_bucket(prefix >> 8, prefix >> 16)] |= 1U << i;
    }

    struct FieldSpan {
      char* start{};
      char* stop{};
      unsigned position{};
    };

    std::array<FieldSpan, 8> spans{};
    unsigned rows{};
    while (has_bytes(cursor, 2) && cursor[0] == ',' && cursor[1] == '{') {
      if (capacity - count < 1 + 2 * size) [[unlikely]] {
        const auto slab = grow_nodes_slab(count);
        nodes = slab.nodes;
        capacity = slab.capacity;
      }
      char* start = cursor + 2;
      char* block = start;
      unsigned seen{};
      unsigned position{};
      while (position < size) {
        if (end - block < 64) return rows;
        auto bits = record_delimiters(block);
        while (bits && position < size) {
          char* stop = block + std::countr_zero(bits);
          bits &= bits - 1;
          if (stop - start < 4 || !has_bytes(start, 16) ||
              *stop != (position + 1 == size ? '}' : ','))
            return rows;
          auto candidates =
              buckets[record_bucket(static_cast<unsigned char>(start[1]),
                                    static_cast<unsigned char>(start[2]))];
          // Only colliding prefixes need full comparisons in this pass.
          while (candidates && !std::has_single_bit(candidates) &&
                 !members[std::countr_zero(candidates)].matches(start))
            candidates &= candidates - 1;
          if (!candidates) return rows;
          const auto member = std::countr_zero(candidates);
          seen |= 1U << member;
          spans[member] = {.start = start, .stop = stop, .position = position++};
          start = stop + 1;
        }
        block += 64;
      }
      if (seen != (1U << size) - 1) return rows;
      // Decode in a stable type order, storing key/value siblings in wire order.
      for (unsigned i = 0; i < size; ++i) {
        const auto& span = spans[i];
        auto* wire = span.start;
        if (span.stop - wire <= static_cast<std::ptrdiff_t>(members[i].length) ||
            !read_scalar_field(wire, nodes, count + 1 + 2 * span.position,
                               members[i]) ||
            wire != span.stop)
          return rows;
      }
      const std::uint32_t row_end = count + 1 + 2 * size;
      finish_record(nodes, count, last, row_end, row_end - 1, size);
      cursor = start;
      ++rows;
    }
    return rows;
  }

  static HOSQ_ALWAYS_INLINE auto prefix_xor(std::uint64_t x) noexcept
      -> std::uint64_t {
#if defined(__ARM_FEATURE_CRYPTO)
    return static_cast<std::uint64_t>(vmull_p64(x, ~std::uint64_t{0}));
#else
    x ^= x << 1;
    x ^= x << 2;
    x ^= x << 4;
    x ^= x << 8;
    x ^= x << 16;
    x ^= x << 32;
    return x;
#endif
  }

  struct MixedDelimiters {
    std::uint64_t delims;
    std::uint64_t brackets;
  };

  // Find ',', '}', '[', ']' in 64 bytes in a single NEON load.
  static HOSQ_ALWAYS_INLINE auto record_mixed_delimiters(
      const char* block) noexcept -> MixedDelimiters {
#if defined(__ARM_NEON) && defined(__AARCH64EL__)
    const auto bytes = vld4q_u8(::hosq::detail::byte_data(block));
    auto pack = [&](auto pred) -> std::uint64_t {
      const auto low = vorrq_u8(vandq_u8(pred(bytes.val[0]), vdupq_n_u8(0x11)),
                                vandq_u8(pred(bytes.val[1]), vdupq_n_u8(0x22)));
      const auto high = vorrq_u8(vandq_u8(pred(bytes.val[2]), vdupq_n_u8(0x44)),
                                 vandq_u8(pred(bytes.val[3]), vdupq_n_u8(0x88)));
      return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(
                               vreinterpretq_u16_u8(vorrq_u8(low, high)), 4)),
                           0);
    };
    const auto delims = pack([](uint8x16_t chars) -> uint8x16_t {
      return vorrq_u8(vceqq_u8(chars, vdupq_n_u8(',')),
                      vceqq_u8(chars, vdupq_n_u8('}')));
    });
    const auto brackets = pack([](uint8x16_t chars) -> uint8x16_t {
      return vorrq_u8(vceqq_u8(chars, vdupq_n_u8('[')),
                      vceqq_u8(chars, vdupq_n_u8(']')));
    });
    return {delims, brackets};
#else
    std::uint64_t delims{}, brackets{};
    for (unsigned i = 0; i < 64; ++i) {
      if (block[i] == ',' || block[i] == '}') delims |= std::uint64_t{1} << i;
      if (block[i] == '[' || block[i] == ']') brackets |= std::uint64_t{1} << i;
    }
    return {delims, brackets};
#endif
  }

  // Permuted record decoder supporting both scalar fields and nested scalar
  // arrays (e.g. Int64/Double/String arrays, empty arrays). Pass 1 masks out
  // commas inside [...] via prefix-XOR so field discovery is branch-free on
  // field kind; Pass 2 decodes in fixed schema order (scalar/array first,
  // strings last so in-place unescaping never runs before non-string fields
  // validate) and stores key/value siblings in wire order while appending
  // array elements at tail_pos.
  [[gnu::noinline]] auto read_permuted_mixed_records(
      char*& cursor, Node*& nodes, std::uint32_t& count, std::uint32_t& capacity,
      std::uint32_t& last, RecordMember* members, unsigned size,
      bool& failed_after_mutation) -> unsigned {
    std::array<unsigned, 32> buckets{};
    std::array<unsigned, 8> int_fields{}, dbl_fields{}, lit_fields{},
        str_fields{}, iarr_fields{}, darr_fields{}, sarr_fields{};
    unsigned n_int = 0, n_dbl = 0, n_lit = 0, n_str = 0, n_iarr = 0, n_darr = 0,
             n_sarr = 0;
    for (unsigned i = 0; i < size; ++i) {
      const auto prefix = static_cast<unsigned>(members[i].prefix);
      buckets[record_bucket(prefix >> 8, prefix >> 16)] |= 1U << i;
      switch (members[i].kind) {
        case DomKind::Int64:
        case DomKind::Uint64:
          int_fields[n_int++] = i;
          break;
        case DomKind::Double:
          dbl_fields[n_dbl++] = i;
          break;
        case DomKind::Bool:
        case DomKind::Null:
          lit_fields[n_lit++] = i;
          break;
        case DomKind::String:
          str_fields[n_str++] = i;
          break;
        case DomKind::Array:
          if (members[i].elem_kind == DomKind::Int64 ||
              members[i].elem_kind == DomKind::Uint64)
            iarr_fields[n_iarr++] = i;
          else if (members[i].elem_kind == DomKind::Double)
            darr_fields[n_darr++] = i;
          else if (members[i].elem_kind == DomKind::String)
            sarr_fields[n_sarr++] = i;
          else
            return 0;  // Unknown element kind: let run_impl handle until
                       // learned.
          break;
        default:
          return 0;
      }
    }

    struct FieldSpan {
      char* start{};
      char* stop{};
      unsigned position{};
    };

    std::array<FieldSpan, 8> spans{};
    unsigned rows{};
    const unsigned full_mask = (1U << size) - 1;
    while (has_bytes(cursor, 2) && cursor[0] == ',' && cursor[1] == '{') {
      if (capacity - count < 1 + 2 * size) [[unlikely]] {
        const auto slab = grow_nodes_slab(count);
        nodes = slab.nodes;
        capacity = slab.capacity;
      }
      char* start = cursor + 2;
      char* block = start;
      unsigned seen{};
      unsigned position{};
      std::uint64_t in_bracket = 0;
      while (position < size) {
        if (end - block < 64) return rows;
        const auto m = record_mixed_delimiters(block);
        const std::uint64_t inside = prefix_xor(m.brackets) ^ in_bracket;
        in_bracket =
            static_cast<std::uint64_t>(static_cast<std::int64_t>(inside) >> 63);
        auto bits = m.delims & ~inside;
        while (bits && position < size) {
          char* stop = block + std::countr_zero(bits);
          bits &= bits - 1;
          if (stop - start < 4 || !has_bytes(start, 16) ||
              *stop != (position + 1 == size ? '}' : ','))
            return rows;
          auto candidates =
              buckets[record_bucket(static_cast<unsigned char>(start[1]),
                                    static_cast<unsigned char>(start[2]))];
          while (candidates && !std::has_single_bit(candidates) &&
                 !members[std::countr_zero(candidates)].matches(start))
            candidates &= candidates - 1;
          if (!candidates) return rows;
          const auto member =
              static_cast<unsigned>(std::countr_zero(candidates));
          seen |= 1U << member;
          spans[member] = {.start = start, .stop = stop, .position = position++};
          start = stop + 1;
        }
        block += 64;
      }
      if (seen != full_mask) return rows;

      // Decode grouped by field kind (zero per-field kind dispatch).
      std::uint32_t tail = count + 1 + 2 * size;
      auto prep_key = [&](unsigned i, char*& wire, std::uint32_t& v_idx,
                          std::uint32_t& next_sib)
                          HOSQ_ALWAYS_INLINE_ATTR -> bool {
        const auto& span = spans[i];
        const auto& member = members[i];
        wire = span.start;
        if (span.stop - wire <= static_cast<std::ptrdiff_t>(member.length) ||
            !member.matches(wire))
          return false;
        const std::uint32_t k_idx = count + 1 + 2 * span.position;
        v_idx = k_idx + 1;
        next_sib = (span.position + 1 == size) ? kNone : k_idx + 2;
        nodes[k_idx] =
            Node{.kind = DomKind::String,
                 .aux = member.hint,
                 .next_sibling = v_idx,
                 .count = member.key_len,
                 .index = static_cast<std::uint32_t>(wire + 1 - base)};
        wire += member.length;
        return true;
      };

      for (unsigned k = 0; k < n_int; ++k) {
        const unsigned i = int_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) ||
            !record_integer(wire, nodes[v_idx], next_sib) ||
            wire != spans[i].stop)
          return rows;
      }
      for (unsigned k = 0; k < n_dbl; ++k) {
        const unsigned i = dbl_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) ||
            !record_double(wire, nodes[v_idx], next_sib, '}') ||
            wire != spans[i].stop)
          return rows;
      }
      for (unsigned k = 0; k < n_lit; ++k) {
        const unsigned i = lit_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) ||
            !record_literal(wire, nodes[v_idx], next_sib, members[i].kind) ||
            wire != spans[i].stop)
          return rows;
      }
      for (unsigned k = 0; k < n_iarr; ++k) {
        const unsigned i = iarr_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) || *wire != '[') return rows;
        char* p = wire + 1;
        if (*p == ']') {
          nodes[v_idx] =
              Node{.kind = DomKind::Array, .next_sibling = next_sib, .count = 0};
          nodes[v_idx].set_children(kNone, kNone);
          if (p + 1 != spans[i].stop) return rows;
        } else {
          const std::uint32_t arr_first = tail;
          std::uint32_t elem_count = 0;
          for (;;) {
            if (tail >= capacity) [[unlikely]] {
              const auto slab = grow_nodes_slab(tail);
              nodes = slab.nodes;
              capacity = slab.capacity;
            }
            if (!record_integer(p, nodes[tail], tail + 1)) return rows;
            ++tail;
            ++elem_count;
            if (*p == ',') {
              ++p;
              continue;
            }
            if (*p != ']' || p + 1 != spans[i].stop) return rows;
            nodes[tail - 1].next_sibling = kNone;
            nodes[v_idx] = Node{.kind = DomKind::Array,
                                .next_sibling = next_sib,
                                .count = elem_count};
            nodes[v_idx].set_children(arr_first, tail - 1);
            break;
          }
        }
      }
      for (unsigned k = 0; k < n_darr; ++k) {
        const unsigned i = darr_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) || *wire != '[') return rows;
        char* p = wire + 1;
        if (*p == ']') {
          nodes[v_idx] =
              Node{.kind = DomKind::Array, .next_sibling = next_sib, .count = 0};
          nodes[v_idx].set_children(kNone, kNone);
          if (p + 1 != spans[i].stop) return rows;
        } else {
          const std::uint32_t arr_first = tail;
          std::uint32_t elem_count = 0;
          for (;;) {
            if (tail >= capacity) [[unlikely]] {
              const auto slab = grow_nodes_slab(tail);
              nodes = slab.nodes;
              capacity = slab.capacity;
            }
            if (!record_double(p, nodes[tail], tail + 1, ']')) return rows;
            ++tail;
            ++elem_count;
            if (*p == ',') {
              ++p;
              continue;
            }
            if (*p != ']' || p + 1 != spans[i].stop) return rows;
            nodes[tail - 1].next_sibling = kNone;
            nodes[v_idx] = Node{.kind = DomKind::Array,
                                .next_sibling = next_sib,
                                .count = elem_count};
            nodes[v_idx].set_children(arr_first, tail - 1);
            break;
          }
        }
      }
      bool row_mutated = false;
      for (unsigned k = 0; k < n_sarr; ++k) {
        const unsigned i = sarr_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) || *wire != '[') {
          if (row_mutated) failed_after_mutation = true;
          return rows;
        }
        char* p = wire + 1;
        if (*p == ']') {
          nodes[v_idx] =
              Node{.kind = DomKind::Array, .next_sibling = next_sib, .count = 0};
          nodes[v_idx].set_children(kNone, kNone);
          if (p + 1 != spans[i].stop) {
            if (row_mutated) failed_after_mutation = true;
            return rows;
          }
        } else {
          const std::uint32_t arr_first = tail;
          std::uint32_t elem_count = 0;
          for (;;) {
            if (tail >= capacity) [[unlikely]] {
              const auto slab = grow_nodes_slab(tail);
              nodes = slab.nodes;
              capacity = slab.capacity;
            }
            if (!record_string(p, nodes[tail], tail + 1, row_mutated)) {
              if (row_mutated) failed_after_mutation = true;
              return rows;
            }
            ++tail;
            ++elem_count;
            if (*p == ',') {
              ++p;
              continue;
            }
            if (*p != ']' || p + 1 != spans[i].stop) {
              if (row_mutated) failed_after_mutation = true;
              return rows;
            }
            nodes[tail - 1].next_sibling = kNone;
            nodes[v_idx] = Node{.kind = DomKind::Array,
                                .next_sibling = next_sib,
                                .count = elem_count};
            nodes[v_idx].set_children(arr_first, tail - 1);
            break;
          }
        }
      }
      for (unsigned k = 0; k < n_str; ++k) {
        const unsigned i = str_fields[k];
        char* wire{};
        std::uint32_t v_idx{}, next_sib{};
        if (!prep_key(i, wire, v_idx, next_sib) ||
            !record_string(wire, nodes[v_idx], next_sib, row_mutated) ||
            wire != spans[i].stop) {
          if (row_mutated) failed_after_mutation = true;
          return rows;
        }
      }
      nodes[count] =
          Node{.kind = DomKind::Object, .next_sibling = tail, .count = size};
      nodes[count].set_children(count + 1, count + 2 * size);
      last = count;
      count = tail;
      cursor = start;
      ++rows;
    }
    return rows;
  }

  struct RecordCursor {
    char* cur;
    Node* nodes;
    std::uint32_t count;
    std::uint32_t capacity;
    std::uint32_t last;
  };

  // Try complete adjacent objects in spare slots. Neither the input nor the
  // published nodes change until all members and the closing brace match
  // (unless an in-place string unescape runs, in which case a mid-row failure
  // signals the caller to fall back cleanly on the unmodified source buffer).
  [[gnu::noinline]] auto read_records(RecordCursor& rc,
                                      bool& failed_after_mutation) -> unsigned {
    char*& cursor = rc.cur;
    Node*& nodes = rc.nodes;
    std::uint32_t& count = rc.count;
    std::uint32_t& capacity = rc.capacity;
    std::uint32_t& last = rc.last;
    std::array<RecordMember, 8> members;
    bool all_scalar = true;
    const auto size = record_members(nodes, last, members, all_scalar);
    if (size == 0) return 0;
    // Check if any array member holds nested homogeneous scalar objects
    // (e.g. Order::items -> LineItem[]).
    std::array<RecordMember, 8> sub_members;
    unsigned sub_size = 0;
    int sub_field = -1;
    if (!all_scalar) {
      std::uint32_t k_idx = ::hosq::detail::dom_first_child(nodes[last]);
      for (unsigned i = 0; i < size; ++i) {
        const std::uint32_t v_idx = nodes[k_idx].next_sibling;
        if (members[i].kind == DomKind::Array &&
            members[i].elem_kind == DomKind::Object) {
          if (sub_field >= 0) return 0;
          bool sub_scalar = true;
          sub_size = record_members(
              nodes, ::hosq::detail::dom_first_child(nodes[v_idx]), sub_members,
              sub_scalar);
          if (sub_size == 0 || !sub_scalar) return 0;
          sub_field = static_cast<int>(i);
        }
        k_idx = nodes[v_idx].next_sibling;
      }
    }
    unsigned rows{};
    if (all_scalar) {
      if (has_bytes(cursor, 2) && cursor[0] == ',' && cursor[1] == '{') {
        while (has_bytes(cursor, 2) && cursor[0] == ',' && cursor[1] == '{') {
          if (capacity - count < 1 + 2 * size) [[unlikely]] {
            const auto slab = grow_nodes_slab(count);
            nodes = slab.nodes;
            capacity = slab.capacity;
          }
          char* wire = cursor + 2;
          bool matched = true;
          for (unsigned i = 0; i < size; ++i) {
            if (!has_bytes(wire, 16) ||
                !read_scalar_field(wire, nodes, count + 1 + 2 * i, members[i]) ||
                peek(wire) != (i + 1 == size ? '}' : ',')) {
              matched = false;
              break;
            }
            ++wire;
          }
          if (!matched) {
            return rows + read_permuted_records(cursor, nodes, count, capacity,
                                                last, members.data(), size);
          }
          const std::uint32_t row_end = count + 1 + 2 * size;
          finish_record(nodes, count, last, row_end, row_end - 1, size);
          cursor = wire;
          ++rows;
        }
        return rows;
      }
      // Pretty-printed homogeneous scalar records (e.g. Stop, LineItem).
      auto skip_indent = [&](char* p) HOSQ_ALWAYS_INLINE_ATTR -> char* {
        if (peek(p) == '\n') {
          ++p;
          if constexpr (std::endian::native == std::endian::little) {
            if (has_bytes(p, 8)) {
              std::uint64_t w{};
              std::memcpy(&w, p, 8);
              const auto diff = w ^ 0x2020202020202020ULL;
              if (diff == 0) {
                p += 8;
              } else {
                p += static_cast<unsigned>(std::countr_zero(diff)) / 8;
                if (static_cast<unsigned char>(peek(p)) > ' ') return p;
              }
            }
          }
        }
        return skip_ws_ptr(p);
      };
      for (;;) {
        if (peek(cursor) != ',') break;
        char* wire = skip_indent(cursor + 1);
        if (peek(wire) != '{') break;
        wire = skip_indent(wire + 1);
        if (capacity - count < 1 + 2 * size) [[unlikely]] {
          const auto slab = grow_nodes_slab(count);
          nodes = slab.nodes;
          capacity = slab.capacity;
        }
        bool matched = true;
        for (unsigned i = 0; i < size; ++i) {
          const auto& m = members[i];
          if (!has_bytes(wire, 16) || !m.matches(wire)) {
            matched = false;
            break;
          }
          const std::uint32_t k_idx = count + 1 + 2 * i;
          nodes[k_idx] =
              Node{.kind = DomKind::String,
                   .aux = m.hint,
                   .next_sibling = k_idx + 1,
                   .count = m.key_len,
                   .index = static_cast<std::uint32_t>(wire + 1 - base)};
          wire += m.length;
          auto& val = nodes[k_idx + 1];
          const auto next = k_idx + 2;
          bool ok_v = false;
          if (m.kind == DomKind::String) {
            bool dummy_mut = false;
            ok_v = record_string(wire, val, next, dummy_mut);
            if (dummy_mut) {
              failed_after_mutation = true;
              return rows;
            }
          } else if (m.kind == DomKind::Double) {
            ok_v = record_double(wire, val, next, '}');
          } else if (m.kind == DomKind::Int64 || m.kind == DomKind::Uint64) {
            ok_v = record_integer(wire, val, next);
          } else {
            ok_v = record_literal(wire, val, next, m.kind);
          }
          if (!ok_v) {
            matched = false;
            break;
          }
          if (static_cast<unsigned char>(peek(wire)) <= ' ')
            wire = skip_indent(wire);
          if (peek(wire) != (i + 1 == size ? '}' : ',')) {
            matched = false;
            break;
          }
          ++wire;
          if (i + 1 < size && static_cast<unsigned char>(peek(wire)) <= ' ')
            wire = skip_indent(wire);
        }
        if (!matched) return rows;
        const std::uint32_t row_end = count + 1 + 2 * size;
        finish_record(nodes, count, last, row_end, row_end - 1, size);
        cursor = wire;
        ++rows;
      }
      return rows;
    }
    if (!all_scalar && sub_field < 0 && has_bytes(cursor, 2) &&
        cursor[0] == ',' && cursor[1] == '{') {
      // Compact mixed-record arrays (scalars + nested arrays): check if the
      // next row starts with the first template key; if not, jump directly to
      // the branch-free NEON permuted-mixed decoder.
      if (!has_bytes(cursor + 2, 16) || !members[0].matches(cursor + 2)) {
        return read_permuted_mixed_records(cursor, nodes, count, capacity, last,
                                           members.data(), size,
                                           failed_after_mutation);
      }
    }
    auto skip_indent_gen = [&](char* p) HOSQ_ALWAYS_INLINE_ATTR -> char* {
      if (peek(p) == '\n') {
        ++p;
        if constexpr (std::endian::native == std::endian::little) {
          if (has_bytes(p, 8)) {
            std::uint64_t w{};
            std::memcpy(&w, p, 8);
            const auto diff = w ^ 0x2020202020202020ULL;
            if (diff == 0) {
              p += 8;
            } else {
              p += static_cast<unsigned>(std::countr_zero(diff)) / 8;
              if (static_cast<unsigned char>(peek(p)) > ' ') return p;
            }
          }
        }
      }
      return skip_ws_ptr(p);
    };
    auto read_sub_object_array = [&](char*& wire, std::uint32_t& pos,
                                     bool& row_mutated) -> bool {
      if (peek(wire) != '[') return false;
      const std::uint32_t arr_idx = pos++;
      char* p = wire + 1;
      if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_indent_gen(p);
      if (peek(p) == ']') {
        nodes[arr_idx] =
            Node{.kind = DomKind::Array, .next_sibling = pos, .count = 0};
        nodes[arr_idx].set_children(kNone, kNone);
        wire = p + 1;
        return true;
      }
      const std::uint32_t first_obj = pos;
      std::uint32_t last_obj = kNone;
      std::uint32_t obj_count = 0;
      for (;;) {
        if (peek(p) != '{') return false;
        ++p;
        if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_indent_gen(p);
        if (capacity - pos < 1 + 2 * sub_size) [[unlikely]] {
          const auto slab = grow_nodes_slab(pos);
          nodes = slab.nodes;
          capacity = slab.capacity;
        }
        const std::uint32_t obj_idx = pos;
        std::uint32_t fpos = obj_idx + 1;
        for (unsigned j = 0; j < sub_size; ++j) {
          const auto& sm = sub_members[j];
          if (!has_bytes(p, 16) || !sm.matches(p)) return false;
          nodes[fpos] = Node{.kind = DomKind::String,
                             .aux = sm.hint,
                             .next_sibling = fpos + 1,
                             .count = sm.key_len,
                             .index = static_cast<std::uint32_t>(p + 1 - base)};
          p += sm.length;
          auto& sval = nodes[fpos + 1];
          const auto snext = fpos + 2;
          bool sok = false;
          if (sm.kind == DomKind::String)
            sok = record_string(p, sval, snext, row_mutated);
          else if (sm.kind == DomKind::Int64 || sm.kind == DomKind::Uint64)
            sok = record_integer(p, sval, snext);
          else if (sm.kind == DomKind::Double)
            sok = record_double(p, sval, snext, '}');
          else
            sok = record_literal(p, sval, snext, sm.kind);
          if (!sok) return false;
          fpos = snext;
          if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_indent_gen(p);
          const char sep = (j + 1 == sub_size) ? '}' : ',';
          if (peek(p) != sep) return false;
          ++p;
          if (j + 1 < sub_size && static_cast<unsigned char>(peek(p)) <= ' ')
            p = skip_indent_gen(p);
        }
        nodes[fpos - 1].next_sibling = kNone;
        nodes[obj_idx] = Node{
            .kind = DomKind::Object, .next_sibling = fpos, .count = sub_size};
        nodes[obj_idx].set_children(obj_idx + 1, fpos - 1);
        last_obj = obj_idx;
        pos = fpos;
        ++obj_count;
        if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_indent_gen(p);
        if (peek(p) == ',') {
          ++p;
          if (static_cast<unsigned char>(peek(p)) <= ' ') p = skip_indent_gen(p);
          continue;
        }
        if (peek(p) != ']') return false;
        nodes[last_obj].next_sibling = kNone;
        nodes[arr_idx] = Node{
            .kind = DomKind::Array, .next_sibling = pos, .count = obj_count};
        nodes[arr_idx].set_children(first_obj, last_obj);
        wire = p + 1;
        return true;
      }
    };
    for (;;) {
      if (peek(cursor) != ',') break;
      char* wire = cursor + 1;
      if (peek(wire) != '{') {
        wire = skip_indent_gen(wire);
        if (peek(wire) != '{') break;
      }
      ++wire;
      if (static_cast<unsigned char>(peek(wire)) <= ' ')
        wire = skip_indent_gen(wire);
      if (capacity - count < 1 + 2 * size) [[unlikely]] {
        const auto slab = grow_nodes_slab(count);
        nodes = slab.nodes;
        capacity = slab.capacity;
      }
      std::uint32_t pos = count + 1;
      std::uint32_t last_val_idx = pos;
      bool row_mutated = false;
      for (unsigned i = 0; i < size; ++i) {
        last_val_idx = pos + 1;
        bool ok_field = false;
        if (std::cmp_equal(i, sub_field)) {
          if (has_bytes(wire, 16) && members[i].matches(wire)) {
            if (capacity - pos < 2) [[unlikely]] {
              const auto slab = grow_nodes_slab(pos);
              nodes = slab.nodes;
              capacity = slab.capacity;
            }
            const std::uint32_t key_idx = pos;
            const std::uint32_t val_idx = pos + 1;
            nodes[key_idx] =
                Node{.kind = DomKind::String,
                     .aux = members[i].hint,
                     .next_sibling = val_idx,
                     .count = members[i].key_len,
                     .index = static_cast<std::uint32_t>(wire + 1 - base)};
            wire += members[i].length;
            pos = val_idx;
            ok_field = read_sub_object_array(wire, pos, row_mutated);
          }
        } else {
          ok_field = has_bytes(wire, 16) &&
                     read_record_field(wire, nodes, pos, capacity, members[i],
                                       row_mutated);
        }
        if (!ok_field) {
          if (row_mutated) {
            failed_after_mutation = true;
            return rows;
          }
          if (sub_field < 0 && has_bytes(cursor, 2) && cursor[0] == ',' &&
              cursor[1] == '{')
            return rows + read_permuted_mixed_records(
                              cursor, nodes, count, capacity, last,
                              members.data(), size, failed_after_mutation);
          return rows;
        }
        if (static_cast<unsigned char>(peek(wire)) <= ' ')
          wire = skip_indent_gen(wire);
        const char expect = (i + 1 == size) ? '}' : ',';
        if (peek(wire) != expect) {
          if (row_mutated) {
            failed_after_mutation = true;
            return rows;
          }
          if (sub_field < 0 && has_bytes(cursor, 2) && cursor[0] == ',' &&
              cursor[1] == '{')
            return rows + read_permuted_mixed_records(
                              cursor, nodes, count, capacity, last,
                              members.data(), size, failed_after_mutation);
          return rows;
        }
        ++wire;
        if (i + 1 < size && static_cast<unsigned char>(peek(wire)) <= ' ')
          wire = skip_indent_gen(wire);
      }
      finish_record(nodes, count, last, pos, last_val_idx, size);
      cursor = wire;
      ++rows;
    }
    return rows;
  }

  auto run(char*& cur_io, bool root_is_object) -> bool {
#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
    if (::hosq::json::detail::DomKeyJit::worthwhile(
            cur_io, static_cast<std::size_t>(end - cur_io)))
      return run_impl<true>(cur_io, root_is_object);
#endif
    return run_impl<false>(cur_io, root_is_object);
  }

  template <bool Adaptive>
  auto run_impl(char*& cur_io, bool root_is_object) -> bool {
    constexpr std::size_t kStackCap = 128;
    const std::size_t depth_limit = std::min(max_depth, kStackCap);
    // Initialize frames on descent and key slots on insertion. Clearing all
    // 128 frames here writes 8 KiB even for a single scalar member.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    std::array<Frame, kStackCap> frames;
    // Separate per-depth probe backoff so sizeof(Frame) stays 64 bytes.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    std::array<std::uint8_t, kStackCap> probe_skip;
    auto* const stack = frames.data();
    std::size_t sp = 0;

    // Keep all hot pointers and counters in local register variables.
    char* const arena_base = base;
    const char* const arena_end = end;
    Node* nodes = data->nodes.data();
    auto capacity = static_cast<std::uint32_t>(data->nodes.capacity());
    std::uint32_t node_count_local = 0;
    char* cur = skip_ws_ptr(cur_io);

    auto push_leaf = [&](DomKind kind, std::uint8_t aux, std::uint32_t cnt,
                         std::uint64_t payload) HOSQ_ALWAYS_INLINE_ATTR -> void {
      nodes[node_count_local] =
          Node::leaf(kind, aux, node_count_local + 1, cnt, payload);
      ++node_count_local;
    };

    auto push_container = [&](DomKind kind)
                              HOSQ_ALWAYS_INLINE_ATTR -> std::uint32_t {
      const std::uint32_t idx = node_count_local++;
      nodes[idx] = Node{.kind = kind};
      return idx;
    };

    auto parse_string = [&](std::uint32_t& out_off, std::uint32_t& out_len)
                            HOSQ_ALWAYS_INLINE_ATTR -> bool {
      char* const start = cur + 1;
      if constexpr (Borrowed) {
        std::uint8_t hint = 0;
        if (has_bytes(start, 16)) {
          const auto plain = find_special_16(start);
          if (plain < 16 && start[plain] == '"') {
            cur = start + plain + 1;
            out_off = static_cast<std::uint32_t>(start - arena_base);
            out_len = static_cast<std::uint32_t>(plain);
            push_leaf(DomKind::String, 0, out_len, out_off);
            return true;
          }
        }
        const auto* next = inspect_string(start, arena_end, out_len, hint);
        if (!next) return false;
        cur = arena_base + (next - arena_base);
        out_off = static_cast<std::uint32_t>(start - arena_base);
        push_leaf(DomKind::String, hint, out_len, out_off);
        return true;
      }
      if constexpr (std::endian::native == std::endian::little) {
        if (static_cast<unsigned char>(*start) >= 0x80u) [[unlikely]] {
          char* uq = start;
          for (unsigned n = 0; n < 8; ++n) {
            std::uint32_t u{};
            std::memcpy(&u, uq, 4);
            if (!is_utf8_seq3_le(u)) break;
            uq += 3;
          }
          if (*uq == '"') {
            const auto len = static_cast<std::uint32_t>(uq - start);
            cur = uq + 1;
            out_off = static_cast<std::uint32_t>(start - arena_base);
            out_len = len;
            push_leaf(DomKind::String, ::hosq::detail::kDomPlainJsonString, len,
                      out_off);
            return true;
          }
          std::uint8_t hint = 0;
          std::uint32_t len = 0;
          char* next_cur = cur;
          if (!finish_string_in_place(start, start, arena_end, len, next_cur,
                                      hint))
            return false;
          cur = next_cur;
          out_off = static_cast<std::uint32_t>(start - arena_base);
          out_len = len;
          push_leaf(DomKind::String, hint, len, out_off);
          return true;
        }
      }
      auto plain = find_special_16(start);
      if (plain == 16) [[unlikely]] {
        const auto next8 = find_special_16(start + 16);
        plain += next8;
        if (next8 == 16) {
          plain += ::hosq::detail::string_codec::find_plain_prefix_simd<false>(
              start + 32, static_cast<std::size_t>(arena_end - (start + 32)));
        }
      }
      char* q = start + plain;
      std::uint8_t hint = ::hosq::detail::kDomPlainJsonString;
      auto len = static_cast<std::uint32_t>(plain);
      if (*q == '"') [[likely]] {
        cur = q + 1;
      } else {
        hint = 0;
        char* next_cur = cur;
        if (!finish_string_in_place(start, q, arena_end, len, next_cur, hint))
          return false;
        cur = next_cur;
      }
      out_off = static_cast<std::uint32_t>(start - arena_base);
      out_len = len;
      push_leaf(DomKind::String, hint, len, out_off);
      return true;
    };

    auto parse_real_slow = [&](const char* start)
                               HOSQ_ALWAYS_INLINE_ATTR -> bool {
      double d{};
      const char* parsed_end = nullptr;
      if (Reader::try_read_binary64(start, arena_end, d, parsed_end))
          [[likely]] {
        cur = arena_base + (parsed_end - arena_base);
        push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
        return true;
      }
      return false;
    };

    auto parse_number = [&]() HOSQ_ALWAYS_INLINE_ATTR -> bool {
      char* const start = cur;
      char* q = cur;
      bool neg = false;
      if (*q == '-') {
        neg = true;
        ++q;
      }
      const unsigned first = static_cast<unsigned char>(*q) - '0';
      if (first > 9) [[unlikely]]
        return false;
      std::uint64_t acc = first;
      std::size_t digits = 1;
      ++q;
      bool overflow = false;
      if (first == 0) {
        if (static_cast<unsigned char>(*q) - '0' <= 9u) [[unlikely]]
          return false;
      } else if (static_cast<unsigned char>(*q) - '0' <= 9u) {
        acc = acc * 10 + (static_cast<unsigned char>(*q) - '0');
        ++digits;
        ++q;
#if HOSQ_USE_FAST_FLOAT
        // Two digits consumed. The padded input permits an eight-byte
        // load, and up to 19 decimal digits always fit in uint64_t.
        if (static_cast<unsigned char>(*q) - '0' <= 9u) {
          while (digits <= 11 && has_bytes(q, 8)) {
            const auto chunk = fast_float::read8_to_u64(q);
            if (!fast_float::is_made_of_eight_digits_fast(chunk)) {
              if constexpr (std::endian::native == std::endian::little) {
                const auto bytes = static_cast<std::uint32_t>(chunk);
                std::uint32_t value{};
                if (read_four_digits(bytes, value)) {
                  acc = acc * 10000 + value;
                  digits += 4;
                  q += 4;
                }
              }
              break;
            }
            acc = acc * 100000000ULL +
                  fast_float::parse_eight_digits_unrolled(chunk);
            digits += 8;
            q += 8;
          }
        }
#endif
        while (digits < 19) {
          const unsigned digit = static_cast<unsigned char>(*q) - '0';
          if (digit > 9) break;
          acc = acc * 10 + digit;
          ++digits;
          ++q;
        }
        if (digits == 19) [[unlikely]] {
          for (;;) {
            const unsigned digit = static_cast<unsigned char>(*q) - '0';
            if (digit > 9) break;
            if (acc > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
              overflow = true;
            else
              acc = acc * 10 + digit;
            ++digits;
            ++q;
          }
        }
      }
      const char c = *q;
      if (c != '.' && c != 'e' && c != 'E') [[likely]] {
        cur = q;
        if (!overflow) [[likely]] {
          if (neg) {
            if (acc <= static_cast<std::uint64_t>(
                           std::numeric_limits<std::int64_t>::max()) +
                           1ULL) [[likely]] {
              push_leaf(DomKind::Int64, 0, 0,
                        static_cast<std::uint64_t>(0ULL - acc));
              return true;
            }
          } else {
            const auto kind =
                acc <= static_cast<std::uint64_t>(
                           std::numeric_limits<std::int64_t>::max())
                    ? DomKind::Int64
                    : DomKind::Uint64;
            push_leaf(kind, 0, 0, acc);
            return true;
          }
        }
        double d{};
        const auto res =
            ::hosq::detail::number_from_chars<double, true>(start, q, d);
        if (res.ec != std::errc{} || res.ptr != q) return false;
        push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
        return true;
      }

      if (c == '.' && digits < 15) [[likely]] {
        char* r = q + 1;
        const unsigned f0 = static_cast<unsigned char>(*r) - '0';
        if (f0 > 9) [[unlikely]]
          return false;
        std::uint64_t sig = acc * 10 + f0;
        std::size_t frac = 1;
        if constexpr (std::endian::native == std::endian::little) {
          std::uint32_t bytes{};
          if (has_bytes(r, 7)) std::memcpy(&bytes, r, sizeof(bytes));
          std::uint32_t value{};
          if (digits <= 11 && read_four_digits(bytes, value)) {
            sig = acc * 10000 + value;
            frac = 4;
            // Six-place decimals can be converted directly from millionths.
            const unsigned d4 = static_cast<unsigned char>(r[4]) - '0';
            const unsigned d5 = static_cast<unsigned char>(r[5]) - '0';
            if (digits <= 3 && d4 < 10 && d5 < 10 &&
                (static_cast<unsigned char>(r[6]) - '0' > 9u && r[6] != 'e' &&
                 r[6] != 'E')) {
              const auto fixed =
                  static_cast<std::uint32_t>(sig) * 100 + d4 * 10 + d5;
              const auto value6 = static_cast<double>(fixed) / 1000000.0;
              cur = r + 6;
              push_leaf(DomKind::Double,
                        static_cast<std::uint8_t>(fixed >= 1000), 0,
                        std::bit_cast<std::uint64_t>(neg ? -value6 : value6));
              return true;
            }
          }
        }
#if HOSQ_USE_FAST_FLOAT
        if (frac == 4 && has_bytes(r, 8)) {
          const char* next = r;
          const auto block = fast_float::read8_to_u64(next);
          if (fast_float::is_made_of_eight_digits_fast(block)) {
            double value{};
            if (!long_fraction(next, neg, acc, block, value))
              return parse_real_slow(start);
            cur = arena_base + (next - arena_base);
            push_leaf(DomKind::Double, 0, 0,
                      std::bit_cast<std::uint64_t>(value));
            return true;
          }
        }
#endif
        std::size_t tot = digits + frac;
        r += frac;
        bool fast_ok = true;
        for (;;) {
          const unsigned d = static_cast<unsigned char>(*r) - '0';
          if (d > 9) break;
          if (tot >= 15) {
            fast_ok = false;
            break;
          }
          sig = sig * 10 + d;
          ++tot;
          ++frac;
          ++r;
        }
        if (fast_ok && *r != 'e' && *r != 'E') [[likely]] {
          double d = static_cast<double>(sig) / kPow10[frac];
          if (neg) d = -d;
          cur = r;
          // A bounded decimal with at most six places can recover its
          // original millionths by rounding the binary64 value.
          const bool exact_millionths =
              frac <= 6 && acc < 4294 && std::abs(d) >= 0.001;
          push_leaf(DomKind::Double, static_cast<std::uint8_t>(exact_millionths),
                    0, std::bit_cast<std::uint64_t>(d));
          return true;
        }
      }

      return parse_real_slow(start);
    };

    // Active container state held in local registers.
    std::uint32_t cur_ctn =
        push_container(root_is_object ? DomKind::Object : DomKind::Array);
    std::uint32_t cur_last = kNone;
    std::uint32_t cur_count = 0;
    stack[0].large_hash_id = kNone;
    probe_skip[0] = 0;
    std::uint64_t cur_bloom = 0;
    bool cur_is_obj = root_is_object;

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
    std::optional<::hosq::json::detail::DomKeyJit> keys;
#endif
    auto parse_key = [&]() HOSQ_ALWAYS_INLINE_ATTR -> bool {
      const std::uint32_t key_idx = node_count_local;
      if (peek(cur) != '"') [[unlikely]]
        return false;
#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
      const char* const wire = cur;
      // Train on records inside arrays. Compare at most 15 key bytes and
      // inspect the following value tag, including on unpadded borrowed input.
      const bool eligible =
          Adaptive && sp != 0 && cur_count < 8 &&
          nodes[stack[sp - 1].container_idx].kind == DomKind::Array &&
          has_bytes(cur, 16);
      if (eligible) {
        if (!keys) keys.emplace();
        if (cur_count == 0) keys->begin_object();
        if (const auto* field = keys->match(cur)) {
          const auto bit = std::uint64_t{1} << field->hash;
          if ((cur_bloom & bit) == 0 &&
              (field->kinds & keys->scalar_kind(cur[field->size])) != 0) {
            const auto offset = static_cast<std::uint32_t>(cur + 1 - arena_base);
            push_leaf(DomKind::String,
                      Borrowed ? 0 : ::hosq::detail::kDomPlainJsonString,
                      field->size - 3, offset);
            stack[sp].small_idx[cur_count] = key_idx;
            cur_bloom |= bit;
            cur += field->size;
            return true;
          }
        }
      }
#endif
      std::uint32_t k_off = 0, k_len = 0;
      if (!parse_string(k_off, k_len)) [[unlikely]]
        return false;
      if constexpr (Borrowed) {
        // Escaped keys require equality on decoded bytes. Retry with the
        // token reader, which keeps their decoded spellings in map-local
        // scratch.
        if (nodes[key_idx].aux == ::hosq::detail::kDomDeferredString)
          return false;
      }
      if (cur_count < 8) [[likely]] {
        // Only key bytes may affect the filter, even after in-place unescaping.
        // The input arena has space for a four-byte load past a short key.
        std::uint32_t w{};
        if (has_bytes(arena_base + k_off, sizeof(w)))
          std::memcpy(&w, arena_base + k_off, sizeof(w));
        else
          std::memcpy(&w, arena_base + k_off, k_len);
        if constexpr (std::endian::native == std::endian::little) {
          if (k_len < 4) w &= (1u << (8 * k_len)) - 1;
        } else if (k_len < 4)
          w = 0;
        // Mix the length away from the first byte of short ASCII keys.
        const auto h6 = ((w ^ (k_len << 24)) * 0x9e3779b9u) >> 26;
        const std::uint64_t bit = std::uint64_t{1} << h6;
        if ((cur_bloom & bit) != 0) [[unlikely]] {
          for (std::uint32_t i = 0; i < cur_count; ++i) {
            const auto& kn = nodes[stack[sp].small_idx[i]];
            if (kn.count == k_len &&
                (k_len == 0 || std::memcmp(arena_base + kn.offset(),
                                           arena_base + k_off, k_len) == 0))
                [[unlikely]]
              return false;
          }
        }
#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
        // Parsing has validated the key. In-place unescaping shortens its
        // spelling, so only unchanged compact member prefixes are learned.
        if (eligible && k_len >= 1 && k_len <= 12 && cur - wire == k_len + 2 &&
            *cur == ':' &&
            (Borrowed ||
             nodes[key_idx].aux == ::hosq::detail::kDomPlainJsonString)) {
          keys->observe(wire, k_len + 3, h6, keys->scalar_kind(cur[1]));
        }
#endif
        cur_bloom |= bit;
        stack[sp].small_idx[cur_count] = key_idx;
      } else if (stack[sp].large_hash_id == kInlineLargeId &&
                 cur_count < kInlineLargeCap / 2) {
        std::uint32_t slot =
            fast_key_hash(arena_base + k_off, k_len) & kInlineLargeMask;
        for (;;) {
          const std::uint32_t existing = inline_large_tab.slots[slot];
          if (existing == kNone) {
            inline_large_tab.slots[slot] = key_idx;
            break;
          }
          const auto& n = nodes[existing];
          if (n.count == k_len &&
              (k_len == 0 || std::memcmp(arena_base + n.offset(),
                                         arena_base + k_off, k_len) == 0))
              [[unlikely]]
            return false;
          slot = (slot + 1) & kInlineLargeMask;
        }
      } else {
        stack[sp].count = cur_count;
        if (!insert_large_key(nodes, stack[sp], key_idx, k_off, k_len))
            [[unlikely]]
          return false;
      }
      if (peek(cur) != ':') {
        cur = skip_ws_ptr(cur);
        if (peek(cur) != ':') return false;
      }
      ++cur;
      if (peek(cur) == ' ')
        ++cur;
      else if (static_cast<unsigned char>(peek(cur)) <= ' ')
        cur = skip_ws_ptr(cur);
      return true;
    };

    // Specialize the two loops so array elements never pay for key handling.
    // A parent counts its value before descending. On return it can resume
    // directly at the delimiter without revisiting the key or value.
    enum class Step { Descend, Close, Invalid };
    auto scan = [&]<bool Object>() HOSQ_ALWAYS_INLINE_ATTR -> Step {
      constexpr char close = Object ? '}' : ']';
      if (peek(cur) == close && cur_count == 0) return Step::Close;
      for (;;) {
        // The root reservation guarantees at least one slot. An object
        // needs a second slot for the value following its key.
        if (node_count_local >= capacity - (Object ? 1u : 0u)) [[unlikely]] {
          const auto slab = grow_nodes_slab(node_count_local);
          nodes = slab.nodes;
          capacity = slab.capacity;
        }
        if constexpr (Object) {
          if (!parse_key()) return Step::Invalid;
        }
        cur_last = node_count_local;
        ++cur_count;
        const char c = peek(cur);
        if constexpr (!Object) {
          if (static_cast<unsigned char>(c - '0') <= 9u && has_bytes(cur, 2) &&
              cur[1] == ',') {
            // The padded arena permits an eight-byte lookahead. Each 16-bit
            // lane must hold one digit followed by a comma. A final value
            // always goes through the outer loop, which records cur_last.
            if constexpr (std::endian::native == std::endian::little) {
              if (has_bytes(cur, 8) && cur[3] == ',' &&
                  capacity - node_count_local >= 4) {
                std::uint64_t bytes{};
                std::memcpy(&bytes, cur, sizeof(bytes));
                constexpr std::uint64_t lanes = 0x0001000100010001ULL;
                if ((bytes & (lanes * 0xff00)) == lanes * (',' << 8) &&
                    (((bytes - lanes * '0') | (bytes + lanes * 0x46)) &
                     (lanes * 0x80)) == 0) {
                  for (unsigned i = 0; i < 4; ++i)
                    push_leaf(DomKind::Int64, 0, 0, (bytes >> (16 * i)) & 15);
                  cur_count += 3;
                  cur = skip_ws_ptr(cur + 8);
                  continue;
                }
              }
            }
            push_leaf(DomKind::Int64, 0, 0, static_cast<unsigned>(c - '0'));
            cur = skip_ws_ptr(cur + 2);
            continue;
          }
          // Fast path for homogeneous integer arrays (e.g. sensor series).
          if (cur_count == 1 &&
              (c == '-' || static_cast<unsigned char>(c - '0') <= 9u)) {
            char* p = cur;
            if (record_integer(p, nodes[node_count_local],
                               node_count_local + 1) &&
                peek(p) == ',') {
              ++node_count_local;
              cur = skip_ws_ptr(p + 1);
              for (;;) {
                if (node_count_local >= capacity) [[unlikely]] {
                  const auto slab = grow_nodes_slab(node_count_local);
                  nodes = slab.nodes;
                  capacity = slab.capacity;
                }
                char* q = cur;
                if (!record_integer(q, nodes[node_count_local],
                                    node_count_local + 1))
                  break;
                const char sep = peek(q);
                if (sep == ',') {
                  cur_last = node_count_local++;
                  ++cur_count;
                  cur = skip_ws_ptr(q + 1);
                  continue;
                }
                if (sep == ']' || static_cast<unsigned char>(sep) <= ' ') {
                  char* after = sep == ']' ? q : skip_ws_ptr(q);
                  if (peek(after) == ']') {
                    cur_last = node_count_local++;
                    ++cur_count;
                    cur = after;
                    return Step::Close;
                  }
                }
                break;
              }
              continue;
            }
          }
        }
        if (c == '-' || static_cast<unsigned char>(c - '0') <= 9u) {
          if (!parse_number()) [[unlikely]]
            return Step::Invalid;
        } else if (c == '"') {
          std::uint32_t off = 0, len = 0;
          if (!parse_string(off, len)) [[unlikely]]
            return Step::Invalid;
        } else if (c == '{' || c == '[') {
          if (c != '[' || sp + 1 >= depth_limit ||
              !read_short_decimal_array(cur, nodes, node_count_local, capacity))
            return Step::Descend;
        } else if (c == 't') {
          if (!has_bytes(cur, 4) || std::memcmp(cur, "true", 4) != 0)
            return Step::Invalid;
          cur += 4;
          push_leaf(DomKind::Bool, 1, 0, 0);
        } else if (c == 'f') {
          if (!has_bytes(cur, 5) || std::memcmp(cur, "false", 5) != 0)
            return Step::Invalid;
          cur += 5;
          push_leaf(DomKind::Bool, 0, 0, 0);
        } else if (c == 'n') {
          if (!has_bytes(cur, 4) || std::memcmp(cur, "null", 4) != 0)
            return Step::Invalid;
          cur += 4;
          push_leaf(DomKind::Null, 0, 0, 0);
        } else {
          return Step::Invalid;
        }
        if (static_cast<unsigned char>(peek(cur)) <= ' ') cur = skip_ws_ptr(cur);
        if (peek(cur) != ',') break;
        cur = skip_ws_ptr(cur + 1);
      }
      return peek(cur) == close ? Step::Close : Step::Invalid;
    };

    for (;;) {
      const Step step = cur_is_obj ? scan.template operator()<true>()
                                   : scan.template operator()<false>();
      if (step == Step::Invalid) [[unlikely]]
        return false;
      if (step == Step::Descend) {
        if (sp + 1 >= depth_limit) [[unlikely]]
          return false;
        auto& parent = stack[sp++];
        parent.container_idx = cur_ctn;
        parent.last_idx = cur_last;
        parent.count = cur_count;
        parent.bloom = cur_bloom;
        cur_is_obj = *cur == '{';
        cur_ctn = push_container(cur_is_obj ? DomKind::Object : DomKind::Array);
        cur_last = kNone;
        cur_count = 0;
        stack[sp].large_hash_id = kNone;
        probe_skip[sp] = 0;
        cur_bloom = 0;
        cur = skip_ws_ptr(cur + 1);
        continue;
      }
      for (;;) {
        if (stack[sp].large_hash_id != kNone) [[unlikely]] {
          if (stack[sp].large_hash_id == kInlineLargeId)
            inline_large_in_use = false;
          else
            --active_hashes;
        }
        ++cur;
        if (cur_count != 0) nodes[cur_last].next_sibling = kNone;
        auto& container = nodes[cur_ctn];
        container.count = cur_count;
        container.set_children(cur_count == 0 ? kNone : cur_ctn + 1, cur_last);
        container.next_sibling = node_count_local;
        if (sp == 0) {
          node_count = node_count_local;
          cur_io = cur;
          return true;
        }
        {
          const auto& pf = stack[--sp];
          cur_ctn = pf.container_idx;
          cur_last = pf.last_idx;
          cur_count = pf.count;
          cur_bloom = pf.bloom;
          cur_is_obj = nodes[cur_ctn].kind == DomKind::Object;
        }
        if (!cur_is_obj && nodes[cur_last].kind == DomKind::Object) {
          if (probe_skip[sp] != 0) {
            --probe_skip[sp];
          } else {
            RecordCursor rc{cur, nodes, node_count_local, capacity, cur_last};
            bool failed_after_mutation = false;
            const auto rows = read_records(rc, failed_after_mutation);
            if (failed_after_mutation) [[unlikely]]
              return false;
            cur = rc.cur;
            nodes = rc.nodes;
            node_count_local = rc.count;
            capacity = rc.capacity;
            cur_last = rc.last;
            cur_count += rows;
            // Bound unsuccessful probing when a document changes shape, but
            // allow one retry after the first row in case row 0 had an empty
            // nested array (e.g. items: []).
            if (rows == 0 && cur_count >= 2) probe_skip[sp] = 31;
          }
        }
        if (peek(cur) != ',') cur = skip_ws_ptr(cur);
        if (peek(cur) == ',') {
          cur = skip_ws_ptr(cur + 1);
          break;
        }
        if (peek(cur) != (cur_is_obj ? '}' : ']')) return false;
      }
    }
  }
};

}  // namespace json_dom_detail

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
    borrow(Dom& dom, std::span<char> input) -> bool {
  if (input.empty()) return false;
  BoundedReader reader;
  typename BoundedReader::state_type state{};
  reader.reset(state, {input.data(), input.size()});
  if (!reader.next_token(state)) return false;
  ::hosq::detail::DomData data;
  data.borrowed = std::make_unique<::hosq::detail::DomData::Borrowed>();
  data.borrowed->input = input;
  data.borrowed->restore = json_dom_detail::materialize_string;
  data.nodes.reserve(input.size() / 7 + 16);
  const auto type = reader.current_token(state).type;
  // A closing delimiter also terminates every number. Once the last byte is
  // known to be nonnumeric, digit loops can read their terminator directly.
  const bool terminated = input.back() == ']' || input.back() == '}' ||
                          input.back() == ' ' || input.back() == '\n' ||
                          input.back() == '\t' || input.back() == '\r';
  if (::hosq::detail::use_fast_paths && terminated &&
      (type == TokenType::ObjectBegin || type == TokenType::ArrayBegin) &&
      input.size() < (std::size_t{1} << 31) && MaxDepth > 0 &&
      Reader::is_round_to_nearest()) {
    char* const base = input.data();
    char* cur = base + (state.pos - state.begin);
    json_dom_detail::DirectJsonDomParser<BoundedReader, true> parser{
        .data = &data,
        .base = base,
        .end = base + input.size(),
        .max_depth = std::min<std::size_t>(128, MaxDepth)};
    if (parser.run(cur, type == TokenType::ObjectBegin) &&
        parser.skip_ws_ptr(cur) == parser.end) {
      data.nodes.set_size_unchecked(parser.node_count);
      data.nodes[0].next_sibling = ::hosq::detail::kDomNullIdx;
      dom = ::hosq::detail::DomInternalAccess::make(std::move(data));
      return true;
    }
    data.nodes.set_size_unchecked(0);
  }
  std::string scratch;
  auto scalar = [&]() -> bool {
    if (reader.current_token(state).context !=
        static_cast<std::uint8_t>(JsonTokenContext::string))
      return ::hosq::detail::append_dom_scalar(data, reader, state, scratch);
    ::hosq::detail::resolve_dom_scalar_token(reader, state);
    if (reader.error(state)) return false;
    const auto& token = reader.current_token(state);
    if (token.offset >= input.size() ||
        token.length >= input.size() - token.offset)
      return false;
    const auto* first = input.data() + token.offset;
    const auto* end = first + token.length + 1;
    std::uint32_t length{};
    std::uint8_t hint{};
    if (json_dom_detail::inspect_string(first, end, length, hint) != end)
      return false;
    ::hosq::detail::push_dom_leaf(data, DomKind::String, hint, length,
                                  token.offset);
    return true;
  };
  if (!::hosq::detail::append_dom_tree<json_dom_detail::BorrowedKeys>(
          data, reader, state, 0, 128, scalar) ||
      !::hosq::next_token<Expect::document_end>(reader, state) ||
      reader.current_token(state).type != TokenType::End || reader.error(state))
    return false;
  dom = ::hosq::detail::DomInternalAccess::make(std::move(data));
  return true;
}

template <std::size_t MaxDepth, hosq::json::InputPadding Padding,
          hosq::json::WhitespaceMode Mode, FrameStorage StorageMode>
auto DecodeDom<hosq::json::FastReader<MaxDepth, Padding, Mode, StorageMode>>::
    capture(Reader& reader, typename Reader::state_type& st,
            std::size_t max_depth) -> Dom {
  if (::hosq::detail::reader_error(reader, st)) return {};

  auto fallback = [&]() -> Dom {
    ::hosq::detail::DomData data;
    std::string scratch;
    if (!::hosq::detail::append_dom_value(data, reader, st, 0, max_depth,
                                          scratch))
      return {};
    return ::hosq::detail::DomInternalAccess::make(std::move(data));
  };

  const auto& tok = reader.current_token(st);
  const auto remaining = static_cast<std::size_t>(st.end - st.pos);
  if ((tok.type != TokenType::ObjectBegin &&
       tok.type != TokenType::ArrayBegin) ||
      max_depth == 0 || st.ctx_size != 1 ||
      remaining >= (std::size_t{1} << 31) || !Reader::is_round_to_nearest()) {
    return fallback();
  }

  const std::size_t eff_max_depth =
      std::min(max_depth, MaxDepth >= st.ctx_size ? MaxDepth - st.ctx_size + 1
                                                  : std::size_t{0});
  if (eff_max_depth == 0) return fallback();

  // Copy input once into the DOM arena with 16 bytes of zero-padding so
  // plain strings point directly into the arena (zero per-string copies) and
  // inner loops run without per-byte bounds checks.
  ::hosq::detail::DomData data;
  const std::size_t arena_len = remaining + 16;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  data.arena.resize_and_overwrite(
      arena_len,
      [src = st.pos, remaining](char* dst, std::size_t) noexcept -> std::size_t {
        std::memcpy(dst, src, remaining);
        std::memset(dst + remaining, 0, 16);
        return remaining + 16;
      });
#else
  data.arena.reserve(arena_len);
  data.arena.assign(st.pos, remaining);
  data.arena.append(16, '\0');
#endif
  // Initial estimate only. Dense arrays grow in grow_nodes_slab().
  data.nodes.reserve(remaining / 6 + 16);

  char* const base = data.arena.data();
  char* p = base;
  json_dom_detail::DirectJsonDomParser<Reader> parser{
      .data = &data,
      .base = base,
      .end = base + remaining,
      .max_depth = eff_max_depth};
  if (!parser.run(p, tok.type == TokenType::ObjectBegin)) return fallback();
  data.nodes.set_size_unchecked(parser.node_count);
  data.nodes[0].next_sibling = ::hosq::detail::kDomNullIdx;

  const auto consumed = static_cast<std::size_t>(p - base);
  st.pos += consumed;
  st.expect = hosq::json::JsonFastExpect::comma_delimiter;
  if (st.ctx_size > 0) --st.ctx_size;
  st.current = Token{
      .offset = static_cast<std::size_t>(st.pos - 1 - st.begin),
      .length = 1,
      .type = tok.type == TokenType::ObjectBegin ? TokenType::ObjectEnd
                                                 : TokenType::ArrayEnd,
      .context = static_cast<std::uint8_t>(JsonTokenContext::none),
  };
  return ::hosq::detail::DomInternalAccess::make(std::move(data));
}

}  // namespace hosq::ext

namespace hosq::json::detail {

template <class Native, class Ordinary, class Accepted>
template <class Step, class Context>
HOSQ_ALWAYS_INLINE auto NativeInputView<Native, Ordinary, Accepted>::get(
    Native& input, Context& ctx) -> type<Step, Context> {
  if constexpr (std::same_as<type<Step, Context>, Native>)
    return std::move(input);
  else
    return input.materialize(ctx);
}

}  // namespace hosq::json::detail

namespace hosq::ext {

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, StringLiteral Key, class Context>
HOSQ_COLD_NOINLINE auto
DecodeNumber<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_member_fallback(json::detail::MemberInput<Reader, Key, true> input,
                           Context& ctx) const -> std::remove_cvref_t<T> {
  using ScalarInputTag = json::detail::ScalarInput<Reader>;
  ctx.reader().materialize_scalar_member(input.state(ctx));
  return (*this).template operator()<T>(ScalarInputTag{}, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeNumber<json::FastReader<Depth, Padding, Mode, StorageMode>>::operator()(
    json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
    -> std::remove_cvref_t<T> {
  std::remove_cvref_t<T> value{};
  if (ctx.reader().try_read_member_number(input.state(ctx), value)) [[likely]] {
    return value;
  }
  return decode_member_fallback<T>(input, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeNumber<json::FastReader<Depth, Padding, Mode, StorageMode>>::operator()(
    const input_type&, const Context& ctx) const -> std::remove_cvref_t<T> {
  std::remove_cvref_t<T> value{};
  ctx.reader().template read_number<T>(ctx.reader_state(), value);
  return value;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, StringLiteral Key, class Context>
HOSQ_COLD_NOINLINE auto
DecodeNumberInto<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_member_fallback(json::detail::MemberInput<Reader, Key, true> input,
                           Context& ctx) const -> void {
  using ScalarInputTag = json::detail::ScalarInput<Reader>;
  ctx.reader().materialize_scalar_member(input.state(ctx));
  (*this).template operator()<T>(ScalarInputTag{}, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeNumberInto<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(json::detail::MemberInput<Reader, Key, true> input,
           Context& ctx) const -> void {
  std::remove_cvref_t<T> value{};
  if (ctx.reader().try_read_member_number(input.state(ctx), value)) [[likely]] {
    ctx.value() = value;
    return;
  }
  decode_member_fallback<T>(input, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, class Context>
HOSQ_ALWAYS_INLINE auto DecodeNumberInto<json::FastReader<
    Depth, Padding, Mode, StorageMode>>::operator()(const input_type&,
                                                    const Context& ctx) const
    -> void {
  ctx.reader().template read_number<T, true>(ctx.reader_state(), ctx.value());
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_COLD_NOINLINE auto
DecodeStringView<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_member_fallback(json::detail::MemberInput<Reader, Key, true> input,
                           Context& ctx) const -> std::string_view {
  using ScalarInputTag = json::detail::ScalarInput<Reader>;
  ctx.reader().materialize_scalar_member(input.state(ctx));
  return (*this)(ScalarInputTag{}, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeStringView<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(json::detail::MemberInput<Reader, Key, true> input,
           Context& ctx) const -> std::string_view {
  std::string_view value{};
  if (ctx.reader().try_read_member_string_view(input.state(ctx), value))
      [[likely]] {
    return value;
  }
  return decode_member_fallback(input, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Storage, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeStringView<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(const input_type&,
           const DecodeContext<Storage, Reader, Phase>& ctx) const
    -> std::string_view {
  auto view = input_type::materialize(ctx);
  return DecodeStringViewDefault<Reader>{}(view, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_COLD_NOINLINE auto
DecodeBoolean<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_member_fallback(json::detail::MemberInput<Reader, Key, true> input,
                           Context& ctx) const -> bool {
  using ScalarInputTag = json::detail::ScalarInput<Reader>;
  ctx.reader().materialize_scalar_member(input.state(ctx));
  return (*this)(ScalarInputTag{}, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeBoolean<json::FastReader<Depth, Padding, Mode, StorageMode>>::operator()(
    json::detail::MemberInput<Reader, Key, true> input, Context& ctx) const
    -> bool {
  bool value{};
  if (ctx.reader().try_read_member_boolean(input.state(ctx), value)) [[likely]] {
    return value;
  }
  return decode_member_fallback(input, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Storage, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
DecodeBoolean<json::FastReader<Depth, Padding, Mode, StorageMode>>::operator()(
    const input_type&, DecodeContext<Storage, Reader, Phase>& ctx) const
    -> bool {
  auto& st = ctx.reader_state();
  const auto& tok = ctx.reader().current_token(st);
  if (tok.type == TokenType::Scalar && tok.length == unresolved_length) {
    const char* first = st.begin + tok.offset;
    const auto remaining = static_cast<std::size_t>(st.end - first);
    const bool is_true = remaining >= 4 && std::memcmp(first, "true", 4) == 0;
    const bool is_false =
        !is_true && remaining >= 5 && std::memcmp(first, "false", 5) == 0;
    if (is_true || is_false) {
      const std::size_t length = is_true ? 4 : 5;
      const char* end = first + length;
      const bool quoted =
          tok.context == static_cast<std::uint8_t>(JsonTokenContext::string);
      const bool complete =
          quoted
              ? end < st.end && *end == '"'
              : end == st.end ||
                    (json::detail::fast_byte_classes[static_cast<unsigned char>(
                         *end)] &
                     2);
      if (complete) {
        tok.length = length;
        st.pos = end + (quoted ? 1 : 0);
        return is_true;
      }
    }
  }
  auto view = input_type::materialize(ctx);
  return DecodeBooleanDefault<Reader>{}(view, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Storage, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
ScanArray<json::FastReader<Depth, Padding, Mode, StorageMode>>::resolved(
    const DecodeContext<Storage, Reader, Phase>& ctx) -> ArrayView {
  const auto& tok = ctx.reader().current_token(ctx.reader_state());
  if (tok.type != TokenType::ArrayBegin) [[unlikely]]
    hosq::detail::report_reader_error(
        ctx.reader(), ctx.reader_state(),
        hosq::detail::ErrorInfo{.code = ErrorCode::type_mismatch,
                                .offset = tok.offset,
                                .detail = "scan::array expected array"});
  return {};
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Storage, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto
ScanArray<json::FastReader<Depth, Padding, Mode, StorageMode>>::operator()(
    DecodeContext<Storage, Reader, Phase>& ctx) const
    -> json::detail::ArrayInput<Reader> {
  (void)resolved(ctx);
  return {};
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode, auto Scan,
          auto Number, std::size_t N>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           requires {
             typename json::detail::NumberValue<
                 std::remove_cvref_t<decltype(Number)>>::type;
           })
template <class Storage, TryPhase Phase>
HOSQ_COLD_NOINLINE auto DecodeCollect<
    json::FastReader<Depth, Padding, Mode, StorageMode>, Pipeline<Scan, Number>,
    N>::decode_array_fallback(DecodeContext<Storage, Reader, Phase>& ctx) const
    -> std::array<typename Base::terminal_type, N> {
  auto view = input_type::materialize(ctx);
  return Base{}(view, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode, auto Scan,
          auto Number, std::size_t N>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanScalar> &&
           requires {
             typename json::detail::NumberValue<
                 std::remove_cvref_t<decltype(Number)>>::type;
           })
template <class Storage, TryPhase Phase>
HOSQ_ALWAYS_INLINE auto DecodeCollect<
    json::FastReader<Depth, Padding, Mode, StorageMode>, Pipeline<Scan, Number>,
    N>::operator()(const input_type&,
                   DecodeContext<Storage, Reader, Phase>& ctx) const
    -> std::array<typename Base::terminal_type, N> {
  std::array<typename Base::terminal_type, N> values{};
  if (ctx.reader().try_read_number_array(ctx.reader_state(), values)) [[likely]]
    return values;
  return decode_array_fallback(ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <auto First, auto... Rest>
consteval auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::accepts(
    Pipeline<First, Rest...>*) -> bool {
  return std::same_as<std::remove_cvref_t<decltype(First)>,
                      scan::detail::ScanScalar>;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, TryPhase Phase, class Value>
consteval auto EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    supports_scalar_fast_path() -> bool {
  using Pipe = typename Value::decoder_type;
  if constexpr (IsOwnedJsonStringPipeline<Pipe>::value) {
    return true;
  } else if constexpr (accepts(static_cast<Pipe*>(nullptr))) {
    using Ctx = DecodeContext<typename Value::storage_type, Reader, Phase>;
    using Tag = json::detail::MemberInput<Reader, Key>;
    constexpr bool use_const = Value::template decoder_const_invokable<Ctx>;
    constexpr bool accepts_tag =
        use_const ? Pipe::template callable_with_const_context<Ctx, Tag>()
                  : Pipe::template callable_with_mutable_context<Ctx, Tag>();
    if constexpr (accepts_tag) {
      using ActiveContext = std::conditional_t<use_const, const Ctx, Ctx>;
      using Result =
          typename Pipe::template final_output_type<Tag, ActiveContext>;
      return std::same_as<Result, void>;
    }
  }
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Value>
HOSQ_ALWAYS_INLINE auto EntryInput<json::FastReader<
    Depth, Padding, Mode, StorageMode>>::try_read_owned_string(Value& value,
                                                               const char* first,
                                                               const char* end)
    -> const char* {
  const auto plain = ::hosq::detail::string_codec::find_plain_prefix_simd(
      first, static_cast<std::size_t>(end - first));
  const char* const special = first + plain;
  if (special == end) return nullptr;
  if (*special == '"') [[likely]] {
    value.storage().assign(first, plain);
    return special + 1;
  }
  return read_owned_escaped_string(value, first, special, end);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Value>
auto EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    read_owned_escaped_string(Value& value, const char* first,
                              const char* special, const char* end) -> const
    char* {
  std::string decoded;
  const char* const next =
      ::hosq::detail::string_codec::read_escaped_string<true>(first, special,
                                                              end, decoded);
  if (!next) return nullptr;
  value.storage() = std::move(decoded);
  return next;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, TryPhase Phase, class Value>
HOSQ_COLD_NOINLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_owned_string_fallback(Value& value, Reader& reader,
                                 typename Reader::state_type& state) -> void {
  using Pipe = typename Value::decoder_type;
  using Ctx = DecodeContext<typename Value::storage_type, Reader, Phase>;
  using Tag = json::detail::MemberInput<Reader, Key>;
  Ctx ctx{value.storage(), reader, state};
  (void)Pipe::invoke(Tag{}, ctx);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, TryPhase Phase, class Value, class Prepare>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::decode_scalar(
    Value& value, Reader& reader, typename Reader::state_type& state,
    Prepare prepare) -> bool {
  using Pipe = typename Value::decoder_type;
  using Ctx = DecodeContext<typename Value::storage_type, Reader, Phase>;
  using Tag = json::detail::MemberInput<Reader, Key>;
  if constexpr (IsOwnedJsonStringPipeline<Pipe>::value) {
    if (!prepare()) return false;
    const char* p = state.pos;
    if (*p == '"') [[likely]] {
      const char* const first = p + 1;
      if (const char* next = try_read_owned_string(value, first, state.end)) {
        state.current = {
            .offset = static_cast<std::size_t>(first - state.begin),
            .length = static_cast<std::size_t>(next - first - 1),
            .type = TokenType::Scalar,
            .context = static_cast<std::uint8_t>(JsonTokenContext::string)};
        state.pos = next;
        state.expect = json::JsonFastExpect::comma_delimiter;
        return true;
      }
      // A well-framed but invalid body is a fatal error, not a key mismatch.
      if (Reader::string_end(first, state.end) != state.end) {
        reader.report_error(
            state, {ErrorCode::invalid_escape, Reader::off(state, first),
                    "invalid JSON string body"});
        return true;
      }
    }
    decode_owned_string_fallback<Key, Phase>(value, reader, state);
    return true;
  }
  if constexpr (supports_scalar_fast_path<Key, Phase, Value>()) {
    constexpr bool use_const = Value::template decoder_const_invokable<Ctx>;
    if (!prepare()) return false;
    Ctx ctx{value.storage(), reader, state};
    if constexpr (use_const)
      (void)Pipe::invoke(Tag{}, static_cast<const Ctx&>(ctx));
    else
      (void)Pipe::invoke(Tag{}, ctx);
    return true;
  }
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Value>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::decode(
    Value& value, Reader& reader, typename Reader::state_type& state) const
    -> bool {
  return decode_scalar<Key, TryPhase::normal>(
      value, reader, state, [&]() HOSQ_ALWAYS_INLINE_ATTR -> auto {
        return reader.template begin_const_scalar_member<Key>(state);
      });
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_COLD_NOINLINE auto inline EntryInput<
    json::FastReader<Depth, Padding, Mode, StorageMode>>::
    prepare_matched_member_slow(Reader& reader,
                                typename Reader::state_type& state,
                                const char* first, std::size_t key_len) -> bool {
  reader.select_projection_key(state, first, key_len);
  return hosq::next_token<ReadPosition::member_value>(reader, state);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Value>
HOSQ_COLD_NOINLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_matched_member_fallback(Value& value, Reader& reader,
                                   typename Reader::state_type& state,
                                   const char* first) -> bool {
  using Ctx =
      DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
  if (!reader.begin_projection_container_member(state, first + Key.size() + 1)) {
    if (!prepare_matched_member_slow(reader, state, first, Key.size()))
      return false;
  }
  Ctx ctx{value.storage(), reader, state};
  value.decode(ctx);
  return ::hosq::detail::reader_error(reader, state).is_ok();
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <bool Matched, int CommaHint, class Item>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_projected_member(Item& item, Reader& reader,
                            typename Reader::state_type& state,
                            const char* first) -> bool {
  using Entry = std::remove_cvref_t<Item>;
  constexpr auto key = Entry::key_literal;
  using Value = typename Entry::value_type;
  using Ctx =
      DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
  auto& value = ::hosq::detail::EntryAccess::value_elem(item);
  if constexpr (std::is_void_v<decltype(value.decode(std::declval<Ctx&>()))>) {
    if constexpr (supports_scalar_fast_path<key, TryPhase::first, Value>()) {
      if (decode_scalar<key, TryPhase::first>(
              value, reader, state, [&]() HOSQ_ALWAYS_INLINE_ATTR -> auto {
                if constexpr (Matched)
                  return reader.begin_projection_scalar_member(
                      state, first + key.size() + 1);
                else
                  return reader
                      .template begin_const_scalar_member<key, false, CommaHint>(
                          state);
              })) {
        return ::hosq::detail::reader_error(reader, state).is_ok();
      }
      if constexpr (Matched) {
        return decode_matched_member_fallback<key>(value, reader, state, first);
      } else {
        // Leave non-matching keys (or rare non-scalar values) for the
        // matched-key loop right below without duplicating value.decode.
        return false;
      }
    } else {
      if constexpr (Matched) {
        if (!reader.begin_projection_container_member(state,
                                                      first + key.size() + 1)) {
          if (!prepare_matched_member_slow(reader, state, first, key.size()))
            return false;
        }
      } else if (!reader.template try_read_const_member<key, CommaHint>(state))
        return false;
      Ctx ctx{value.storage(), reader, state};
      value.decode(ctx);
      return ::hosq::detail::reader_error(reader, state).is_ok();
    }
  } else {
    return false;
  }
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Value>
consteval auto EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    is_local_value_pipeline() -> bool {
  using Pipe = typename Value::decoder_type;
  return IsOwnedJsonStringPipeline<Pipe>::value ||
         LocalValueTraits<Pipe>::kind != 0;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Value>
HOSQ_ALWAYS_INLINE auto EntryInput<json::FastReader<
    Depth, Padding, Mode, StorageMode>>::try_decode_local_value(Value& value,
                                                                const char*& p,
                                                                const char* end,
                                                                bool can_nest)
    -> bool {
  using Pipe = typename Value::decoder_type;
  if constexpr (IsOwnedJsonStringPipeline<Pipe>::value) {
    if (p >= end || *p != '"') return false;
    if (const char* next = try_read_owned_string(value, p + 1, end)) {
      p = next;
      return true;
    }
    return false;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 1) {
    if (p >= end || *p != '"') return false;
    const char* const first = p + 1;
    const char* const q = Reader::string_end(first, end);
    if (q == end) return false;
    value.storage() =
        std::string_view(first, static_cast<std::size_t>(q - first));
    p = q + 1;
    return true;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 2) {
    using T = typename LocalValueTraits<Pipe>::value_type;
    if (p >= end || *p == '"') return false;
    T parsed{};
    const auto res = Reader::parse_number(p, end, parsed);
    if (res.ec != std::errc{}) return false;
    const char* const q = res.ptr;
    if (q < end &&
        !(json::detail::fast_byte_classes[static_cast<unsigned char>(*q)] & 2))
      return false;
    value.storage() = parsed;
    p = q;
    return true;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 3 ||
                       LocalValueTraits<Pipe>::kind == 5) {
    const auto avail = static_cast<std::size_t>(end - p);
    std::size_t len{};
    bool parsed{};
    if (avail >= 4 && std::memcmp(p, "true", 4) == 0) {
      len = 4;
      parsed = true;
    } else if (avail >= 5 && std::memcmp(p, "false", 5) == 0) {
      len = 5;
      parsed = false;
    } else {
      return false;
    }
    const char* const q = p + len;
    if (q < end &&
        !(json::detail::fast_byte_classes[static_cast<unsigned char>(*q)] & 2))
      return false;
    value.storage() = parsed;
    p = q;
    return true;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 4) {
    using T = typename LocalValueTraits<Pipe>::value_type;
    constexpr bool Floating = LocalValueTraits<Pipe>::floating;
    if (p >= end || *p == '"') return false;
    T parsed{};
    const char* parsed_end = nullptr;
    if (!Reader::template try_parse_typed_number<T, Floating>(p, end, parsed,
                                                              parsed_end))
      return false;
    value.storage() = parsed;
    p = parsed_end;
    return true;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 6) {
    using T = typename LocalValueTraits<Pipe>::elem_type;
    constexpr std::size_t N = LocalValueTraits<Pipe>::size;
    if (!can_nest || p >= end || *p != '[') return false;
    const char* q = p + 1;
    std::array<T, N> parsed{};
    for (std::size_t i = 0; i < N; ++i) {
      if (!Reader::skip_whitespace(q, end)) return false;
      if (*q == '"') return false;
      if constexpr (!std::integral<T>) {
        if (!Reader::is_num_start(*q)) return false;
      }
      const auto res = Reader::parse_number(q, end, parsed[i]);
      if (res.ec != std::errc{}) return false;
      q = res.ptr;
      if (!Reader::skip_whitespace(q, end)) return false;
      if (i + 1 < N) {
        if (*q != ',') return false;
        ++q;
      }
    }
    if constexpr (N == 0) {
      if (!Reader::skip_whitespace(q, end)) return false;
    }
    if (*q != ']') return false;
    value.storage() = parsed;
    p = q + 1;
    return true;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 7) {
    if (static_cast<std::size_t>(end - p) < 4 || std::memcmp(p, "null", 4) != 0)
      return false;
    const char* const q = p + 4;
    if (q < end &&
        !(json::detail::fast_byte_classes[static_cast<unsigned char>(*q)] & 2))
      return false;
    value.storage() = nullptr;
    p = q;
    return true;
  } else if constexpr (LocalValueTraits<Pipe>::kind == 8) {
    using T = typename LocalValueTraits<Pipe>::elem_type;
    constexpr bool Floating = LocalValueTraits<Pipe>::floating;

    if (!can_nest || p >= end || *p != '[') return false;

    const char* q = p + 1;
    if (!Reader::skip_whitespace(q, end)) return false;
    // Stage a short prefix without reallocating the result on each growth.
    // This does not impose a limit on the decoded array.
    std::array<T, 32> prefix{};
    std::size_t prefix_size = 0;
    std::vector<T> parsed;
    if (*q != ']') {
      for (;;) {
        T val{};
        const char* parsed_end = nullptr;
        if (!Reader::template try_parse_typed_number<T, Floating>(q, end, val,
                                                                  parsed_end))
          return false;
        if (prefix_size < prefix.size()) {
          prefix[prefix_size++] = val;
        } else {
          if (parsed.empty()) {
            parsed.reserve(prefix.size() * 2);
            parsed.assign(prefix.begin(), prefix.end());
          }
          parsed.push_back(val);
        }
        q = parsed_end;
        if (!Reader::skip_whitespace(q, end)) return false;
        if (*q == ',') {
          ++q;
          if (!Reader::skip_whitespace(q, end)) return false;
          continue;
        }
        if (*q == ']') break;
        return false;
      }
    }
    if (parsed.empty() && prefix_size)
      parsed.assign(prefix.data(), prefix.data() + prefix_size);
    value.storage() = std::move(parsed);
    p = q + 1;
    return true;
  }
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Item>
HOSQ_COLD_NOINLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_projected_member_cold(Item& item, Reader& reader,
                                 typename Reader::state_type& state,
                                 const char* first) -> bool {
  return decode_projected_member<true>(item, reader, state, first);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    ProjectionCursor::record_local_value(const char* val_start,
                                         const char* val_end) -> void {
  last_val_start = val_start;
  if (*val_start == '"') {
    last_val_kind = 1;
  } else if (*val_start == '[') {
    last_val_kind = 2;
  } else {
    last_val_kind = 0;
  }
  p = val_end;
  has_comma = true;
  dirty = true;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    ProjectionCursor::sync_state(Reader& reader,
                                 typename Reader::state_type& state) -> void {
  if (dirty) {
    state.pos = p;
    state.expect = has_comma ? json::JsonFastExpect::comma_delimiter
                             : json::JsonFastExpect::key_or_end;
    if (last_val_kind == 1) {
      const char* first = last_val_start + 1;
      state.current = Reader::make_tok(
          Reader::off(state, first), static_cast<std::size_t>((p - 1) - first),
          TokenType::Scalar,
          static_cast<std::uint8_t>(JsonTokenContext::string));
    } else if (last_val_kind == 2) {
      state.current =
          Reader::make_tok(Reader::off(state, p - 1), 1, TokenType::ArrayEnd,
                           static_cast<std::uint8_t>(JsonTokenContext::none));
    } else {
      state.current = Reader::make_tok(
          Reader::off(state, last_val_start),
          static_cast<std::size_t>(p - last_val_start), TokenType::Scalar,
          static_cast<std::uint8_t>(JsonTokenContext::literal));
    }
    reader.clear_success_error(state);
    dirty = false;
  }
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    ProjectionCursor::reload_state(const typename Reader::state_type& state)
        -> void {
  p = state.pos;
  has_comma = (state.expect == json::JsonFastExpect::comma_delimiter);
  dirty = false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    ProjectionNoCommit::operator()(std::size_t) const noexcept -> void {}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <std::size_t Idx, class Item>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_ordered_prefix_item(Item& item, Reader& reader,
                               typename Reader::state_type& state,
                               ProjectionCursor& cur) -> bool {
  using Entry = std::remove_cvref_t<Item>;
  constexpr auto Key = Entry::key_literal;
  using Value = typename Entry::value_type;
  using Ctx =
      DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
  auto& value = ::hosq::detail::EntryAccess::value_elem(item);
  if constexpr (!std::is_void_v<decltype(value.decode(std::declval<Ctx&>()))>) {
    return false;
  } else {
    static constexpr auto punctuated = []() -> auto {
      constexpr auto k = Entry::key_literal;
      std::array<char, k.size() + 4> result{};
      result[0] = ',';
      result[1] = '"';
      for (std::size_t i = 0; i < k.size(); ++i) result[i + 2] = k.value[i];
      result[k.size() + 2] = '"';
      result.back() = ':';
      return result;
    }();
    const char* vp = cur.p;
    const char* key_first = nullptr;
    if constexpr (Mode == json::WhitespaceMode::Compact) {
      constexpr std::size_t prefix_len =
          Idx == 0 ? punctuated.size() - 1 : punctuated.size();
      constexpr std::size_t offset = Idx == 0 ? 1 : 0;
      if (static_cast<std::size_t>(cur.end - vp) < prefix_len + 1 ||
          std::memcmp(vp, punctuated.data() + offset, prefix_len) != 0)
        return false;
      key_first = vp + (Idx == 0 ? 1 : 2);
      vp += prefix_len;
      if (Reader::is_ws(*vp)) return false;
    } else {
      if constexpr (Idx > 0) {
        if (!Reader::skip_whitespace(vp, cur.end) || *vp != ',') return false;
        ++vp;
      }
      if (!Reader::skip_whitespace(vp, cur.end)) return false;
      constexpr std::size_t quoted_len = Key.size() + 2;
      if (static_cast<std::size_t>(cur.end - vp) < quoted_len ||
          std::memcmp(vp, punctuated.data() + 1, quoted_len) != 0)
        return false;
      key_first = vp + 1;
      vp += quoted_len;
      if (!Reader::skip_whitespace(vp, cur.end) || *vp != ':') return false;
      ++vp;
      if (!Reader::skip_whitespace(vp, cur.end)) return false;
    }

    if constexpr (is_local_value_pipeline<Value>()) {
      const char* const val_start = vp;
      if (try_decode_local_value(value, vp, cur.end, cur.can_nest)) [[likely]] {
        cur.record_local_value(val_start, vp);
        return true;
      }
      return false;
    } else {
      cur.sync_state(reader, state);
      const bool ok =
          decode_projected_member<true>(item, reader, state, key_first);
      cur.reload_state(state);
      return ok;
    }
  }
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    next_projection_key(const ProjectionCursor& cur) -> const char* {
  const char* q = cur.p;
  if (cur.has_comma) {
    if constexpr (Mode == json::WhitespaceMode::Compact) {
      if (cur.end - q >= 2 && q[0] == ',' && q[1] == '"') return q + 2;
      if (q < cur.end && *q == '}') return nullptr;
    }
    if (!Reader::skip_whitespace(q, cur.end) || *q != ',') return nullptr;
    ++q;
  } else if constexpr (Mode == json::WhitespaceMode::Compact) {
    if (q < cur.end && *q == '"') return q + 1;
    if (q < cur.end && *q == '}') return nullptr;
  }
  if (!Reader::skip_whitespace(q, cur.end) || *q != '"') return nullptr;
  return q + 1;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <bool SkipUnknown, class... Entries>
auto EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_projection_members(
        std::tuple<Entries&...>& entries, Reader& reader,
        typename Reader::state_type& state,
        ::hosq::detail::MemberBits<sizeof...(Entries)>& seen) const -> bool {
  if constexpr ((json::detail::plain_member_key(
                     std::remove_cvref_t<Entries>::key_literal.view()) &&
                 ...)) {
    if (state.error_flag || !reader.in_object(state)) return false;
    if (state.expect == json::JsonFastExpect::comma_delimiter) {
      if (state.current.length == unresolved_length) return false;
    } else if (state.expect != json::JsonFastExpect::key_or_end) {
      return false;
    }

    ProjectionCursor cur{
        .p = state.pos,
        .end = state.end,
        .has_comma = (state.expect == json::JsonFastExpect::comma_delimiter),
        .dirty = false,
        .can_nest = state.ctx_size < Depth,
        .key = nullptr,
        .consumed = false,
    };

    // Ordered prefix directly on the local cursor (p, end).
    if (!cur.has_comma) {
      if constexpr (Mode != json::WhitespaceMode::Compact) {
        (void)Reader::skip_whitespace(cur.p, cur.end);
      }
      [&]<std::size_t... I>(std::index_sequence<I...>)
          HOSQ_ALWAYS_INLINE_ATTR -> auto {
            (void)((decode_ordered_prefix_item<I>(std::get<I>(entries), reader,
                                                  state, cur) &&
                    (seen.set(I), true)) &&
                   ...);
          }(std::index_sequence_for<Entries...>{});
      // A matched value can fail during its actual decode. That is not a
      // miss in the ordered prefix and must not reach the closing brace.
      if (state.error_flag) [[unlikely]]
        return false;
    }

    // After the ordered prefix, dispatch directly from the source key.
    // A rejected candidate or custom skip stays at the original cursor.
    auto handlers = [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
      auto make = [&]<std::size_t J>() -> auto {
        auto& item = std::get<J>(entries);
        auto handler = make_projection_handler(item, reader, state, cur);
        using Item = std::remove_cvref_t<decltype(item)>;
        return meta::make_handler<std::remove_cvref_t<Item>::key_literal>(
            [handler, &cur, &seen]() HOSQ_ALWAYS_INLINE_ATTR mutable -> auto {
              // Replay repeated members through the pipeline so validation
              // and custom steps still run before the storage decision.
              if (seen[J]) {
                cur.consumed = false;
                return;
              }
              handler();
              if (cur.consumed) seen.set(J);
            });
      };
      return std::tuple{make.template operator()<I>()...};
    }(std::index_sequence_for<Entries...>{});
    while ((cur.key = next_projection_key(cur))) {
      if (meta::match_terminated<'"'>(
              std::string_view(cur.key,
                               static_cast<std::size_t>(cur.end - cur.key)),
              handlers, ProjectionNoCommit{})) {
        if (!cur.consumed) {
          cur.sync_state(reader, state);
          return false;
        }
      } else if constexpr (SkipUnknown && Reader::builtin_member_skip()) {
        const char* key_end = Reader::plain_key_end(cur.key, cur.end);
        // An escaped spelling may name a projected field. Resume ordinary
        // key dispatch before consuming this member.
        if (key_end == cur.end || *key_end != '"') {
          cur.sync_state(reader, state);
          return false;
        }
        // Fast local-cursor skip for unknown scalar values (string/literal).
        const char* vp = key_end + 1;
        if (Reader::skip_whitespace(vp, cur.end) && *vp == ':') {
          ++vp;
          if (Reader::skip_whitespace(vp, cur.end)) {
            const char c = *vp;
            if (c == '"') {
              const char* q = Reader::string_end(vp + 1, cur.end);
              if (q < cur.end) [[likely]] {
                cur.record_local_value(vp, q + 1);
                continue;
              }
            } else if (Reader::is_num_start(c) || c == 't' || c == 'f' ||
                       c == 'n') {
              const char* q = vp;
              while (Padding != json::InputPadding::none || q < cur.end) {
                if (json::detail::fast_byte_classes[static_cast<std::uint8_t>(
                        *q)] &
                    2)
                  break;
                ++q;
              }
              cur.record_local_value(vp, q);
              continue;
            }
          }
        }
        cur.sync_state(reader, state);
        reader.select_projection_key(
            state, cur.key, static_cast<std::size_t>(key_end - cur.key));
        if (!hosq::next_token<ReadPosition::member_value>(reader, state))
          return false;
        DecodeContext<void, Reader, TryPhase::first> ctx{reader, state};
        ext::DecodeSkipValue<Reader>{}(ctx);
        cur.reload_state(state);
        if (!::hosq::detail::reader_error(reader, state).is_ok()) return false;
      } else {
        cur.sync_state(reader, state);
        return false;
      }
    }
    const char* q = cur.p;
    if (Reader::skip_whitespace(q, cur.end) && *q == '}') [[likely]] {
      state.current =
          Reader::make_tok(Reader::off(state, q), 1, TokenType::ObjectEnd,
                           static_cast<std::uint8_t>(JsonTokenContext::none));
      state.pos = q + 1;
      reader.pop_ctx(state);
      state.expect = json::JsonFastExpect::comma_delimiter;
      reader.clear_success_error(state);
      return true;
    }
    cur.sync_state(reader, state);
  }
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class... Entries, class Fallback>
HOSQ_COLD_NOINLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    resume_ordered_entries_cold(std::tuple<Entries&...>& entries,
                                std::size_t done, Fallback& fallback) -> void {
  [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
    (void)(((I < done) || fallback(std::get<I>(entries))) && ...);
  }(std::index_sequence_for<Entries...>{});
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class... Entries, class Fallback>
  requires((hosq::detail::ConstKeyEntryT<std::remove_cvref_t<Entries>> && ...) &&
           (json::detail::plain_member_key(
                std::remove_cvref_t<Entries>::key_literal.view()) &&
            ...))
HOSQ_ALWAYS_INLINE auto
EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_ordered_entries(std::tuple<Entries&...>& entries, Reader& reader,
                           typename Reader::state_type& state,
                           Fallback fallback) const -> bool {
  if (state.error_flag || !reader.in_object(state) ||
      state.expect != json::JsonFastExpect::key_or_end) {
    resume_ordered_entries_cold(entries, 0, fallback);
    return false;
  }
  ProjectionCursor cur{
      .p = state.pos,
      .end = state.end,
      .has_comma = false,
      .dirty = false,
      .can_nest = state.ctx_size < Depth,
      .key = nullptr,
      .consumed = false,
  };
  if constexpr (Mode != json::WhitespaceMode::Compact) {
    (void)Reader::skip_whitespace(cur.p, cur.end);
  }
  std::size_t done = 0;
  [&]<std::size_t... I>(std::index_sequence<I...>)
      HOSQ_ALWAYS_INLINE_ATTR -> auto {
        (void)((decode_ordered_prefix_item<I>(std::get<I>(entries), reader,
                                              state, cur)
                    ? (++done, true)
                    : false) &&
               ...);
      }(std::index_sequence_for<Entries...>{});
  if (done == sizeof...(Entries)) [[likely]] {
    const char* q = cur.p;
    if (Reader::skip_whitespace(q, cur.end) && *q == '}') [[likely]] {
      state.current =
          Reader::make_tok(Reader::off(state, q), 1, TokenType::ObjectEnd,
                           static_cast<std::uint8_t>(JsonTokenContext::none));
      state.pos = q + 1;
      reader.pop_ctx(state);
      state.expect = json::JsonFastExpect::comma_delimiter;
      reader.clear_success_error(state);
      return true;
    }
    cur.sync_state(reader, state);
    return false;
  }
  cur.sync_state(reader, state);
  resume_ordered_entries_cold(entries, done, fallback);
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class E, class Result>
HOSQ_ALWAYS_INLINE auto
DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    try_read_typed_array(Reader&, typename Reader::state_type& st, Result& out)
        -> bool {
  using Info = hosq::detail::TypedNumScalarPipeInfo<typename E::decoder_type>;
  if constexpr (Info::value) {
    using T = typename Info::elem_type;
    constexpr bool Floating = Info::floating;
    if (st.error_flag || st.expect != json::JsonFastExpect::value_or_end ||
        st.ctx_size == 0 || st.ctx_stack[st.ctx_size - 1] != 0 ||
        st.current.type != TokenType::ArrayBegin)
      return false;
    const char* p = st.pos;
    if (!Reader::skip_whitespace(p, st.end)) return false;
    if (*p == ']') {
      st.current = {
          .offset = static_cast<std::size_t>(p - st.begin),
          .length = 1,
          .type = TokenType::ArrayEnd,
          .context = static_cast<std::uint8_t>(JsonTokenContext::none)};
      st.pos = p + 1;
      --st.ctx_size;
      st.expect = json::JsonFastExpect::comma_delimiter;
      return true;
    }
    out.reserve(4);
    for (;;) {
      T val{};
      const char* parsed_end = nullptr;
      if (!Reader::template try_parse_typed_number<T, Floating>(p, st.end, val,
                                                                parsed_end)) {
        out.clear();
        return false;
      }
      out.push_back(val);
      p = parsed_end;
      if (!Reader::skip_whitespace(p, st.end)) {
        out.clear();
        return false;
      }
      if (*p == ',') {
        ++p;
        if (!Reader::skip_whitespace(p, st.end)) {
          out.clear();
          return false;
        }
        continue;
      }
      if (*p == ']') {
        st.current = {
            .offset = static_cast<std::size_t>(p - st.begin),
            .length = 1,
            .type = TokenType::ArrayEnd,
            .context = static_cast<std::uint8_t>(JsonTokenContext::none)};
        st.pos = p + 1;
        --st.ctx_size;
        st.expect = json::JsonFastExpect::comma_delimiter;
        return true;
      }
      out.clear();
      return false;
    }
  }
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class K, class V, class Result, class KeyIndex>
HOSQ_ALWAYS_INLINE auto
DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    try_read_typed_mapping(Reader&, typename Reader::state_type& st, Result& out,
                           KeyIndex& key_index) -> bool {
  if constexpr (hosq::detail::IsOwnedTypedStringPipeline<
                    typename K::decoder_type>::value &&
                hosq::detail::IsOwnedTypedStringPipeline<
                    typename V::decoder_type>::value) {
    if (st.error_flag || st.expect != json::JsonFastExpect::key_or_end ||
        st.ctx_size == 0 || st.ctx_stack[st.ctx_size - 1] != 1 ||
        st.current.type != TokenType::ObjectBegin)
      return false;
    const char* p = st.pos;
    const char* const end = st.end;
    if (!Reader::skip_whitespace(p, end)) return false;
    if (*p == '}') {
      st.current = {
          .offset = static_cast<std::size_t>(p - st.begin),
          .length = 1,
          .type = TokenType::ObjectEnd,
          .context = static_cast<std::uint8_t>(JsonTokenContext::none)};
      st.pos = p + 1;
      --st.ctx_size;
      st.expect = json::JsonFastExpect::comma_delimiter;
      return true;
    }

    const auto scan_plain_str = [](const char*& cur, const char* limit,
                                   const char*& str_begin,
                                   std::size_t& str_len) noexcept -> bool {
      if (cur >= limit || *cur != '"') return false;
      ++cur;
      str_begin = cur;
      const auto rem = static_cast<std::size_t>(limit - cur);
      if (rem >= 16) {
        cur +=
            hosq::detail::string_codec::find_plain_prefix_simd<true>(cur, rem);
        if (cur < limit && *cur == '"') {
          str_len = static_cast<std::size_t>(cur - str_begin);
          ++cur;
          return true;
        }
      }
      while (cur < limit) {
        const auto c = static_cast<unsigned char>(*cur);
        if (c == '"') {
          str_len = static_cast<std::size_t>(cur - str_begin);
          ++cur;
          return true;
        }
        if (c < 0x80) {
          if (c < 0x20 || c == '\\') return false;
          ++cur;
        } else if (c >= 0xe1 && c <= 0xef && c != 0xed) {
          if (limit - cur < 3) return false;
          const auto b1 = static_cast<unsigned char>(cur[1]);
          const auto b2 = static_cast<unsigned char>(cur[2]);
          if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) return false;
          cur += 3;
        } else if (c >= 0xc2 && c <= 0xdf) {
          if (limit - cur < 2 ||
              (static_cast<unsigned char>(cur[1]) & 0xc0u) != 0x80u)
            return false;
          cur += 2;
        } else {
          return false;
        }
      }
      return false;
    };

    const std::size_t est = std::min<std::size_t>(
        128, std::max<std::size_t>(8, static_cast<std::size_t>(end - p) / 28));
    out.reserve(est);
    bool strictly_sorted = true;
    auto get_key = [&](std::size_t i) -> const auto& {
      return out.entries()[i].first;
    };

    for (;;) {
      const char* k_begin = nullptr;
      std::size_t k_len = 0;
      if (!scan_plain_str(p, end, k_begin, k_len)) {
        out.clear();
        return false;
      }
      const std::string_view k_sv(k_begin, k_len);
      typename KeyIndex::ProbeResult probe_res{};
      if (strictly_sorted) {
        if (!out.empty()) {
          const auto& last = out.entries().back().first;
          if (!(last < k_sv)) {
            if (last == k_sv) {
              out.clear();
              return false;
            }
            strictly_sorted = false;
            key_index.init_from_existing(out.size(), get_key);
            probe_res = key_index.probe(k_sv, out.size(), get_key);
            if (probe_res.found) {
              out.clear();
              return false;
            }
          }
        }
      } else {
        probe_res = key_index.probe(k_sv, out.size(), get_key);
        if (probe_res.found) {
          out.clear();
          return false;
        }
      }

      if (p >= end) {
        out.clear();
        return false;
      }
      if (*p != ':') {
        if (!Reader::skip_whitespace(p, end) || *p != ':') {
          out.clear();
          return false;
        }
      }
      ++p;
      if (p < end && *p == ' ') {
        ++p;
      } else if (!Reader::skip_whitespace(p, end)) {
        out.clear();
        return false;
      }

      const char* v_begin = nullptr;
      std::size_t v_len = 0;
      if (!scan_plain_str(p, end, v_begin, v_len)) {
        out.clear();
        return false;
      }
      const std::size_t idx = out.size();
      auto& entry = out.entries().emplace_back();
      entry.first.assign(k_begin, k_len);
      entry.second.assign(v_begin, v_len);
      if (!strictly_sorted) key_index.on_insert(idx, probe_res, get_key);

      if (!Reader::skip_whitespace(p, end)) {
        out.clear();
        return false;
      }
      if (*p == ',') {
        ++p;
        if (!Reader::skip_whitespace(p, end)) {
          out.clear();
          return false;
        }
        continue;
      }
      if (*p == '}') {
        st.current = {
            .offset = static_cast<std::size_t>(p - st.begin),
            .length = 1,
            .type = TokenType::ObjectEnd,
            .context = static_cast<std::uint8_t>(JsonTokenContext::none)};
        st.pos = p + 1;
        --st.ctx_size;
        st.expect = json::JsonFastExpect::comma_delimiter;
        return true;
      }
      out.clear();
      return false;
    }
  }
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, bool Floating, StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_typed_number(json::detail::MemberInput<Reader, Key, true> input,
                        const Context& ctx, T& out) const -> bool {
  auto& st = input.state(ctx);
  if (st.error_flag) return true;
  const char* p = st.pos;
  if (*p == '"') return false;
  const char* parsed_end = nullptr;
  if (!Reader::template try_parse_typed_number<T, Floating>(p, st.end, out,
                                                            parsed_end)) {
    if constexpr (Floating && std::same_as<T, double>)
      return json::detail::SemanticScalarCodec::decode_typed_number<T, Floating>(
          input.materialize(ctx), ctx, out);
    return false;
  }
  st.current = {.offset = static_cast<std::size_t>(p - st.begin),
                .length = static_cast<std::size_t>(parsed_end - p),
                .type = TokenType::Scalar,
                .context = static_cast<std::uint8_t>(JsonTokenContext::literal)};
  st.pos = parsed_end;
  st.expect = json::JsonFastExpect::comma_delimiter;
  return true;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T, bool Floating, class Context>
HOSQ_ALWAYS_INLINE auto DecodeSemanticScalar<json::FastReader<
    Depth, Padding, Mode, StorageMode>>::decode_typed_number(const input_type&,
                                                             const Context& ctx,
                                                             T& out) const
    -> bool {
  auto& st = const_cast<typename Reader::state_type&>(ctx.reader_state());
  if (st.error_flag) return true;
  auto& tok = st.current;
  if (tok.type == TokenType::Scalar &&
      tok.context == static_cast<std::uint8_t>(JsonTokenContext::literal) &&
      tok.length == unresolved_length) {
    const char* first = st.begin + tok.offset;
    const char* parsed_end = nullptr;
    if (Reader::template try_parse_typed_number<T, Floating>(first, st.end, out,
                                                             parsed_end)) {
      tok.length = static_cast<std::size_t>(parsed_end - first);
      st.pos = parsed_end;
      return true;
    }
  }
  if constexpr (Floating && std::same_as<T, double>)
    return json::detail::SemanticScalarCodec::decode_typed_number<T, Floating>(
        input_type::materialize(ctx), ctx, out);
  return false;
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context, class T>
HOSQ_COLD_NOINLINE auto
DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_member_fallback(json::detail::MemberInput<Reader, Key, true> input,
                           const Context& ctx, T& output) const -> bool {
  auto view = input.materialize(ctx);
  return (*this)(view, ctx, output);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context, class T>
HOSQ_ALWAYS_INLINE auto
DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(json::detail::MemberInput<Reader, Key, true> input,
           const Context& ctx, T& output) const -> bool {
  auto& st = input.state(ctx);
  if constexpr (std::same_as<T, bool>) {
    if (*st.pos != '"' && ctx.reader().try_read_member_boolean(st, output))
        [[likely]]
      return true;
  } else if constexpr (std::same_as<T, std::nullptr_t>) {
    const char* p = st.pos;
    if (st.end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
        (p + 4 == st.end ||
         (json::detail::fast_byte_classes[static_cast<unsigned char>(p[4])] &
          2))) [[likely]] {
      st.current = {
          .offset = static_cast<std::size_t>(p - st.begin),
          .length = 4,
          .type = TokenType::Scalar,
          .context = static_cast<std::uint8_t>(JsonTokenContext::literal)};
      st.pos = p + 4;
      st.expect = json::JsonFastExpect::comma_delimiter;
      return true;
    }
  }
  return decode_member_fallback(input, ctx, output);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Context, class T>
HOSQ_ALWAYS_INLINE auto DecodeSemanticScalar<json::FastReader<
    Depth, Padding, Mode, StorageMode>>::operator()(const input_type&,
                                                    const Context& ctx,
                                                    T& output) const -> bool {
  auto view = input_type::materialize(ctx);
  return (*this)(view, ctx, output);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Context>
auto DecodeSemanticScalar<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(const ScalarView& view, const Context& ctx,
           SemanticNumber& output) const -> bool {
  const auto& state = ctx.reader_state();
  const auto& token = ctx.reader().current_token(state);
  if (output.requested == SemanticNumber::Category::integer &&
      !::hosq::detail::reader_error(ctx.reader(), state) &&
      token.type == TokenType::Scalar &&
      token.context == static_cast<std::uint8_t>(JsonTokenContext::literal) &&
      token.length != unresolved_length && token.length != 0) {
    const char* first = state.begin + token.offset;
    const char* end = first + token.length;
    const bool negative = *first == '-';
    const char* digits = first + negative;
    if (digits != end && ((*digits >= '1' && *digits <= '9') ||
                          (*digits == '0' && end - digits == 1))) {
      // Consuming the complete token proves the remaining integer grammar.
      // Use bounded reads: this slice may end inside a padded document.
      auto parse = [&](auto value) -> auto {
        const auto result = json::FastReader<>::parse_number(first, end, value);
        if (result.ec != std::errc{} || result.ptr != end) return false;
        output.value = value;
        return true;
      };
      if (negative) {
        if (parse(std::int64_t{})) {
          output.negative_integer = true;
          return true;
        }
      } else if (parse(std::uint64_t{})) {
        return true;
      }
    }
  } else if (output.requested == SemanticNumber::Category::floating &&
             !::hosq::detail::reader_error(ctx.reader(), state) &&
             token.type == TokenType::Scalar &&
             token.context ==
                 static_cast<std::uint8_t>(JsonTokenContext::literal) &&
             token.length != unresolved_length && token.length != 0) {
    const char* first = state.begin + token.offset;
    const char* end = first + token.length;
    const char* p = first + (*first == '-');
    if (p != end && (*p >= '0' && *p <= '9')) {
      const bool leading_zero = *p == '0';
      ++p;
      if (!leading_zero) {
        while (p != end && static_cast<unsigned char>(*p - '0') <= 9) ++p;
      }
      if (p != end && ((*p == '.' && p + 1 != end &&
                        static_cast<unsigned char>(p[1] - '0') <= 9) ||
                       *p == 'e' || *p == 'E')) {
        double value{};
        const auto result =
            hosq::detail::number_from_chars<double, true>(first, end, value);
        if (result.ec == std::errc{} && result.ptr == end) {
          output.value = value;
          return true;
        }
      }
    }
  }
  return json::detail::SemanticScalarCodec::operator()(view, ctx, output);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_COLD_NOINLINE auto
DecodeStringSource<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    decode_member_fallback(json::detail::MemberInput<Reader, Key, true> input,
                           const Context& ctx, std::string_view& output) const
    -> bool {
  auto view = input.materialize(ctx);
  return json::detail::StringSourceCodec::operator()(view, ctx, output);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <StringLiteral Key, class Context>
HOSQ_ALWAYS_INLINE auto
DecodeStringSource<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(json::detail::MemberInput<Reader, Key, true> input,
           const Context& ctx, std::string_view& output) const -> bool {
  auto& st = input.state(ctx);
  if (*st.pos == '"' && ctx.reader().try_read_member_string_view(st, output))
      [[likely]]
    return true;
  return decode_member_fallback(input, ctx, output);
}

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class Context>
HOSQ_ALWAYS_INLINE auto
DecodeStringSource<json::FastReader<Depth, Padding, Mode, StorageMode>>::
operator()(const input_type&, const Context& ctx, std::string_view& output) const
    -> bool {
  auto view = input_type::materialize(ctx);
  return json::detail::StringSourceCodec::operator()(view, ctx, output);
}

namespace json_direct_detail {

// Read up to eight fractional digits with a single load. The caller
// supplies eight readable bytes and room for eight more significant digits.
HOSQ_ALWAYS_INLINE auto append_fraction(const char* ptr, std::uint64_t& sig)
    -> std::size_t {
  if constexpr (std::endian::native != std::endian::little) return 0;
  std::uint64_t word{};
  std::memcpy(&word, ptr, sizeof(word));
  const auto non_digits =
      ((word + 0x4646464646464646ULL) | (word - 0x3030303030303030ULL)) &
      0x8080808080808080ULL;
  // For a short fraction the scalar loop is cheaper than the reduction.
  if ((non_digits & 0x80808080u) != 0) return 0;
  const auto count = static_cast<unsigned>(std::countr_zero(non_digits)) / 8;
  // Shift away the suffix, then reduce pairs of decimal digits in parallel.
  const auto digits = (word << ((8 - count) * 8)) & 0x0f0f0f0f0f0f0f0fULL;
  const auto pairs = (digits * 10 + (digits >> 8)) & 0x00ff00ff00ff00ffULL;
  const auto groups = (pairs * 100 + (pairs >> 16)) & 0x0000ffff0000ffffULL;
  static constexpr std::array<unsigned, 9> powers{
      1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000};
  sig = sig * powers[count] + (groups & 0xffffu) * 10000 + (groups >> 32);
  return count;
}

template <class T>
struct IsDirectObject;

template <class Pipe>
struct IsDirectPipe;

template <class E>
struct IsDirectElem {
  static consteval auto check() -> bool {
    using U = std::remove_cvref_t<E>;
    if constexpr (!::hosq::detail::ElemT<U>)
      return false;
    else
      return IsDirectPipe<typename U::decoder_type>::value;
  }

  static constexpr bool value = check();
};

template <class Step>
struct DirectStepInfo : std::false_type {};

template <class E>
struct DirectStepInfo<decode::detail::TypedArrayImpl<E>>
    : std::bool_constant<IsDirectElem<E>::value &&
                         !std::same_as<typename E::storage_type, bool>> {
  using kind = decode::detail::TypedArrayImpl<E>;
  using elem_type = E;
};

template <class K, class V>
struct DirectStepInfo<decode::detail::TypedMappingImpl<K, V>>
    : std::bool_constant<
          detail::IsOwnedTypedStringPipeline<typename K::decoder_type>::value &&
          detail::IsOwnedTypedStringPipeline<typename V::decoder_type>::value> {
  using kind = decode::detail::TypedMappingImpl<K, V>;
};

template <class E>
struct DirectStepInfo<decode::detail::TypedOptionalImpl<E>>
    : std::bool_constant<IsDirectElem<E>::value> {
  using kind = decode::detail::TypedOptionalImpl<E>;
  using elem_type = E;
};

template <class E>
struct DirectStepInfo<decode::detail::TypedValueImpl<E>>
    : std::bool_constant<IsDirectElem<E>::value> {
  using kind = decode::detail::TypedValueImpl<E>;
  using elem_type = E;
};

template <class Pipe>
struct IsDirectContainerPipe : std::false_type {};

template <auto Step, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::AssignImpl> ||
           std::same_as<std::remove_cvref_t<decltype(Store)>,
                        store::detail::OnceImpl>)
struct IsDirectContainerPipe<Pipeline<Step, Store>>
    : DirectStepInfo<std::remove_cvref_t<decltype(Step)>> {};

template <class Step>
struct IsToObjectStep : std::false_type {};

template <class Target>
struct IsToObjectStep<decode::detail::ToImpl<Target>>
    : std::bool_constant<IsDirectObject<Target>::value> {};

template <class Pipe>
struct IsDirectObjectPipe : std::false_type {};

template <auto Scan, auto Dec, auto Store>
  requires(std::same_as<std::remove_cvref_t<decltype(Scan)>,
                        scan::detail::ScanObject> &&
           (std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::AssignImpl> ||
            std::same_as<std::remove_cvref_t<decltype(Store)>,
                         store::detail::OnceImpl>))
struct IsDirectObjectPipe<Pipeline<Scan, Dec, Store>>
    : IsToObjectStep<std::remove_cvref_t<decltype(Dec)>> {};

template <class Pipe>
inline constexpr bool is_direct_bool_pipe =
    std::same_as<
        Pipe, std::remove_cvref_t<decltype(scan::scalar | decode::typed_boolean |
                                           store::assign)>> ||
    std::same_as<
        Pipe, std::remove_cvref_t<decltype(scan::scalar | decode::typed_boolean |
                                           store::once)>>;

template <class Pipe>
struct IsDirectPipe {
  static constexpr bool value =
      detail::TypedNumScalarPipeInfo<Pipe, true>::value ||
      detail::IsOwnedTypedStringPipeline<Pipe>::value ||
      is_direct_bool_pipe<Pipe> || IsDirectContainerPipe<Pipe>::value ||
      IsDirectObjectPipe<Pipe>::value;
};

template <class Entry>
consteval auto is_direct_entry() -> bool {
  using E = std::remove_cvref_t<Entry>;
  if constexpr (!::hosq::detail::ConstKeyEntryT<E>) {
    return false;
  } else {
    if constexpr (requires { E::alias_literals; }) {
      if constexpr (E::alias_literals.size() > 0) return false;
    }
    constexpr auto key = E::key_literal.view();
    if constexpr (::hosq::detail::string_codec::copyable_prefix<false>(key) !=
                  key.size()) {
      return false;
    } else {
      return IsDirectElem<typename E::value_type>::value;
    }
  }
}

template <class T>
struct IsDirectObject {
  static consteval auto check() -> bool {
    using U = std::remove_cvref_t<T>;
    if constexpr (!::hosq::detail::ObjectSchemaT<U>) {
      return false;
    } else {
      using Tuple = decltype(::hosq::detail::as_tuple(std::declval<U&>()));
      if constexpr (std::tuple_size_v<Tuple> == 0 ||
                    std::tuple_size_v<Tuple> > 64) {
        return false;
      } else {
        return []<std::size_t... I>(std::index_sequence<I...>) -> bool {
          return (is_direct_entry<std::tuple_element_t<I, Tuple>>() && ...);
        }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
      }
    }
  }

  static constexpr bool value = check();
};

template <std::size_t MaxDepth>
struct DirectJsonParser {
  const char* p{};
  const char* end{};

  HOSQ_ALWAYS_INLINE void skip_ws() noexcept {
    while (p < end) {
      const auto c = static_cast<unsigned char>(*p);
      if (c > ' ') [[likely]]
        break;
      if (c == ' ') {
        while (end - p >= 4) {
          std::uint32_t w = 0;
          std::memcpy(&w, p, 4);
          if (w != 0x20202020u) break;
          p += 4;
        }
        while (p < end && *p == ' ') ++p;
        continue;
      }
      if (c == '\n' || c == '\r' || c == '\t') {
        ++p;
        continue;
      }
      break;
    }
  }

  HOSQ_ALWAYS_INLINE auto scan_plain_string(std::string_view& out) noexcept
      -> bool {
    if (p >= end || *p != '"') return false;
    ++p;
    const char* const start = p;
    const auto rem = static_cast<std::size_t>(end - p);
    if (rem >= 16) {
      p += ::hosq::detail::string_codec::find_plain_prefix_simd<true>(p, rem);
      if (p < end && *p == '"') [[likely]] {
        out = std::string_view(start, static_cast<std::size_t>(p - start));
        ++p;
        return true;
      }
    }
    while (p < end) {
      const auto c = static_cast<unsigned char>(*p);
      if (c == '"') {
        out = std::string_view(start, static_cast<std::size_t>(p - start));
        ++p;
        return true;
      }
      if (c < 0x80) {
        if (c < 0x20 || c == '\\') return false;
        ++p;
      } else if (c >= 0xe1 && c <= 0xef && c != 0xed) {
        if (end - p < 3) return false;
        const auto b1 = static_cast<unsigned char>(p[1]);
        const auto b2 = static_cast<unsigned char>(p[2]);
        if (((b1 & 0xc0u) | ((b2 & 0xc0u) >> 2)) != 0xa0u) return false;
        p += 3;
      } else if (c >= 0xc2 && c <= 0xdf) {
        if (end - p < 2 || (static_cast<unsigned char>(p[1]) & 0xc0u) != 0x80u)
          return false;
        p += 2;
      } else {
        return false;
      }
    }
    return false;
  }

  static HOSQ_ALWAYS_INLINE constexpr auto is_num_delim(char c) noexcept
      -> bool {
    return c == ',' || c == '}' || c == ']' || c == ' ' || c == '\n' ||
           c == '\r' || c == '\t';
  }

  template <std::integral T>
  HOSQ_ALWAYS_INLINE auto parse_int(T& out) noexcept -> bool {
    if (p >= end) return false;
    const char* cur = p;
    bool neg = false;
    if (*cur == '-') {
      if constexpr (!std::is_signed_v<T>) return false;
      neg = true;
      ++cur;
      if (cur >= end) return false;
    }
    const unsigned first = static_cast<unsigned char>(*cur) - '0';
    if (first > 9) return false;
    std::uint64_t acc = first;
    ++cur;
    if (first == 0) {
      if (cur < end && !is_num_delim(*cur)) return false;
    } else if (end - cur >= 20) [[likely]] {
      std::size_t digits = 1;
      for (;;) {
        const unsigned d = static_cast<unsigned char>(*cur) - '0';
        if (d > 9) break;
        if (digits >= 19) return false;
        acc = acc * 10 + d;
        ++digits;
        ++cur;
      }
      if (!is_num_delim(*cur)) return false;
    } else {
      std::size_t digits = 1;
      while (cur < end) {
        const unsigned d = static_cast<unsigned char>(*cur) - '0';
        if (d > 9) break;
        if (digits >= 19) return false;
        acc = acc * 10 + d;
        ++digits;
        ++cur;
      }
      if (cur < end && !is_num_delim(*cur)) return false;
    }
    if constexpr (std::is_signed_v<T>) {
      if (neg) {
        const auto max_mag =
            static_cast<std::uint64_t>(std::numeric_limits<T>::max()) + 1ULL;
        if (acc > max_mag) return false;
        out = static_cast<T>(0ULL - acc);
      } else {
        if (acc > static_cast<std::uint64_t>(std::numeric_limits<T>::max()))
          return false;
        out = static_cast<T>(acc);
      }
    } else {
      if (acc > static_cast<std::uint64_t>(std::numeric_limits<T>::max()))
        return false;
      out = static_cast<T>(acc);
    }
    p = cur;
    return true;
  }

  template <std::floating_point T>
  HOSQ_ALWAYS_INLINE auto parse_float(T& out) noexcept -> bool {
    if (p >= end) return false;
    if constexpr (std::same_as<T, double>) {
      static constexpr std::array<double, 16> kPow10 = {
          1e0, 1e1, 1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
          1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
      };
      const char* cur = p;
      bool neg = false;
      if (*cur == '-') {
        neg = true;
        ++cur;
        if (cur >= end) return false;
      }
      const unsigned first = static_cast<unsigned char>(*cur) - '0';
      if (first > 9) return false;
      std::uint64_t sig = first;
      std::size_t digits = 1;
      ++cur;
      bool fast_ok = true;
      if (end - cur >= 20) [[likely]] {
        if (first == 0) {
          if (static_cast<unsigned char>(*cur) - '0' <= 9u) [[unlikely]]
            return false;
        } else {
          for (;;) {
            const unsigned d = static_cast<unsigned char>(*cur) - '0';
            if (d > 9) break;
            if (digits >= 15) {
              fast_ok = false;
              break;
            }
            sig = sig * 10 + d;
            ++digits;
            ++cur;
          }
        }
        std::size_t frac = 0;
        if (fast_ok && *cur == '.') {
          ++cur;
          if (static_cast<unsigned char>(*cur) - '0' > 9u) [[unlikely]]
            return false;
          if (digits <= 7) {
            frac = append_fraction(cur, sig);
            digits += frac;
            cur += frac;
          }
          for (;;) {
            const unsigned d = static_cast<unsigned char>(*cur) - '0';
            if (d > 9) break;
            if (digits >= 15) {
              fast_ok = false;
              break;
            }
            sig = sig * 10 + d;
            ++digits;
            ++frac;
            ++cur;
          }
        }
        if (fast_ok && *cur != 'e' && *cur != 'E') {
          if (!is_num_delim(*cur)) [[unlikely]]
            return false;
          double d = frac == 0 ? static_cast<double>(sig)
                               : (static_cast<double>(sig) / kPow10[frac]);
          if (neg) d = -d;
          out = d;
          p = cur;
          return true;
        }
      } else {
        if (first == 0) {
          if (cur < end && static_cast<unsigned char>(*cur) - '0' <= 9u)
              [[unlikely]]
            return false;
        } else {
          while (cur < end) {
            const unsigned d = static_cast<unsigned char>(*cur) - '0';
            if (d > 9) break;
            if (digits >= 15) {
              fast_ok = false;
              break;
            }
            sig = sig * 10 + d;
            ++digits;
            ++cur;
          }
        }
        std::size_t frac = 0;
        if (fast_ok && cur < end && *cur == '.') {
          ++cur;
          if (cur >= end || static_cast<unsigned char>(*cur) - '0' > 9u)
              [[unlikely]]
            return false;
          while (cur < end) {
            const unsigned d = static_cast<unsigned char>(*cur) - '0';
            if (d > 9) break;
            if (digits >= 15) {
              fast_ok = false;
              break;
            }
            sig = sig * 10 + d;
            ++digits;
            ++frac;
            ++cur;
          }
        }
        if (fast_ok && !(cur < end && (*cur == 'e' || *cur == 'E'))) {
          if (cur < end && !is_num_delim(*cur)) [[unlikely]]
            return false;
          double d = frac == 0 ? static_cast<double>(sig)
                               : (static_cast<double>(sig) / kPow10[frac]);
          if (neg) d = -d;
          out = d;
          p = cur;
          return true;
        }
      }
    }
    double d = 0.0;
#if HOSQ_USE_FAST_FLOAT
    const auto res =
        fast_float::from_chars(p, end, d, fast_float::chars_format::json);
#else
    const char* chk = p;
    if (*chk == '-') ++chk;
    if (chk >= end || static_cast<unsigned char>(*chk) - '0' > 9u) return false;
    if (*chk == '0' && chk + 1 < end &&
        static_cast<unsigned char>(chk[1]) - '0' <= 9u)
      return false;
    const auto res = ::hosq::detail::number_from_chars<double, true>(p, end, d);
    if (res.ptr > p && res.ptr[-1] == '.') return false;
#endif
    if (res.ec != std::errc{} || !std::isfinite(d) ||
        (res.ptr < end && !is_num_delim(*res.ptr))) [[unlikely]]
      return false;
    if (!decode::detail::lossless_float(d, out)) [[unlikely]]
      return false;
    p = res.ptr;
    return true;
  }

  HOSQ_ALWAYS_INLINE auto parse_bool(bool& out) noexcept -> bool {
    if (end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
        (p + 4 == end || is_num_delim(p[4]))) {
      out = true;
      p += 4;
      return true;
    }
    if (end - p >= 5 && std::memcmp(p, "false", 5) == 0 &&
        (p + 5 == end || is_num_delim(p[5]))) {
      out = false;
      p += 5;
      return true;
    }
    return false;
  }

  template <class Pipe, class Storage>
  HOSQ_ALWAYS_INLINE auto parse_elem_storage(Storage& out, std::size_t depth)
      -> bool {
    if constexpr (detail::TypedNumScalarPipeInfo<Pipe, true>::value) {
      using Info = detail::TypedNumScalarPipeInfo<Pipe, true>;
      if constexpr (Info::floating)
        return parse_float(out);
      else
        return parse_int(out);
    } else if constexpr (detail::IsOwnedTypedStringPipeline<Pipe>::value) {
      std::string_view sv;
      if (!scan_plain_string(sv)) return false;
      out.assign(sv.data(), sv.size());
      return true;
    } else if constexpr (is_direct_bool_pipe<Pipe>) {
      return parse_bool(out);
    } else if constexpr (::hosq::detail::ObjectSchemaT<Storage>) {
      return parse_object(out, depth);
    } else if constexpr (IsDirectContainerPipe<Pipe>::value) {
      using Info = IsDirectContainerPipe<Pipe>;
      using Kind = typename Info::kind;
      if constexpr (::hosq::detail::is_specialization_v<
                        Kind, decode::detail::TypedArrayImpl>) {
        return parse_array<typename Info::elem_type>(out, depth);
      } else if constexpr (::hosq::detail::is_specialization_v<
                               Kind, decode::detail::TypedMappingImpl>) {
        return parse_string_mapping(out, depth);
      } else if constexpr (::hosq::detail::is_specialization_v<
                               Kind, decode::detail::TypedOptionalImpl>) {
        using Inner = typename Info::elem_type;
        typename Inner::storage_type val{};
        if (!parse_elem_storage<typename Inner::decoder_type>(val, depth))
          return false;
        out = std::move(val);
        return true;
      } else if constexpr (::hosq::detail::is_specialization_v<
                               Kind, decode::detail::TypedValueImpl>) {
        using Inner = typename Info::elem_type;
        return parse_elem_storage<typename Inner::decoder_type>(out, depth);
      } else {
        return false;
      }
    } else {
      return false;
    }
  }

  template <class Vec>
  void reserve_numeric_array(Vec& out, std::size_t prefix) const {
    // The document tail can contain thousands of unrelated sibling arrays.
    // Count separators only for nearby numeric arrays, where strings and
    // nested containers cannot occur. Parsing below still validates the input.
    const auto remaining = static_cast<std::size_t>(end - p);
    const auto* close = static_cast<const char*>(
        std::memchr(p, ']', std::min<std::size_t>(remaining, 128)));
    if (close) {
      out.reserve(prefix + 1 +
                  static_cast<std::size_t>(std::count(p, close, ',')));
    } else {
      out.reserve(std::clamp<std::size_t>(remaining / 6, 8, 4096));
    }
  }

  template <class Elem, class Vec>
  auto parse_array(Vec& out, std::size_t depth) -> bool {
    if (depth >= MaxDepth || p >= end || *p != '[') return false;
    ++p;
    skip_ws();
    if (p < end && *p == ']') {
      ++p;
      return true;
    }
    using Pipe = typename Elem::decoder_type;
    if constexpr (detail::TypedNumScalarPipeInfo<Pipe, true>::value) {
      using Val = typename Vec::value_type;
      if constexpr (std::same_as<Val, double>) {
        // Decode short floating-point vectors before allocating. Longer
        // arrays continue in the regular loop after this prefix.
        std::array<double, 2> prefix{};
        for (std::size_t i = 0; i < prefix.size(); ++i) {
          if (!parse_elem_storage<Pipe>(prefix[i], depth + 1)) return false;
          skip_ws();
          if (p == end) return false;
          if (*p == ']') {
            ++p;
            if (i == 0) {
              out.push_back(prefix[0]);
            } else if (out.capacity() == 0) {
              out = Vec{prefix[0], prefix[1]};
            } else {
              out.push_back(prefix[0]);
              out.push_back(prefix[1]);
            }
            return true;
          }
          if (*p++ != ',') return false;
          skip_ws();
        }
        reserve_numeric_array(out, prefix.size());
        out.push_back(prefix[0]);
        out.push_back(prefix[1]);
      } else {
        reserve_numeric_array(out, 0);
      }
      return parse_numeric_tail<Pipe>(out, depth);
    } else {
      out.reserve(8);
      for (;;) {
        auto& slot = out.emplace_back();
        if (!parse_elem_storage<Pipe>(slot, depth + 1)) return false;
        skip_ws();
        if (p >= end) return false;
        if (*p == ',') {
          ++p;
          skip_ws();
          continue;
        }
        if (*p == ']') {
          ++p;
          return true;
        }
        return false;
      }
    }
  }

  template <class Pipe, class Vec>
  auto parse_numeric_tail(Vec& out, std::size_t depth) -> bool {
    using Val = typename Vec::value_type;
    for (;;) {
      Val v{};
      if (!parse_elem_storage<Pipe>(v, depth + 1)) [[unlikely]]
        return false;
      out.push_back(v);
      if (p < end && *p == ',') [[likely]] {
        ++p;
        skip_ws();
        continue;
      }
      skip_ws();
      if (p >= end) return false;
      if (*p == ',') {
        ++p;
        skip_ws();
        continue;
      }
      if (*p == ']') {
        ++p;
        return true;
      }
      return false;
    }
  }

  auto parse_string_mapping(MappingValue<std::string, std::string>& out,
                            std::size_t depth) -> bool {
    if (depth >= MaxDepth || p >= end || *p != '{') return false;
    ++p;
    skip_ws();
    if (p < end && *p == '}') {
      ++p;
      return true;
    }
    const std::size_t est = std::min<std::size_t>(
        128, std::max<std::size_t>(8, static_cast<std::size_t>(end - p) / 28));
    out.reserve(est);
    ::hosq::detail::LazyScalarKeyIndex key_index;
    bool strictly_sorted = true;
    auto get_key = [&](std::size_t i) -> const auto& {
      return out.entries()[i].first;
    };
    for (;;) {
      std::string_view ksv;
      if (!scan_plain_string(ksv)) return false;
      ::hosq::detail::LazyScalarKeyIndex::ProbeResult pr{};
      if (strictly_sorted) {
        if (!out.empty()) {
          const auto& last = out.entries().back().first;
          if (!(last < ksv)) {
            if (last == ksv) return false;
            strictly_sorted = false;
            key_index.init_from_existing(out.size(), get_key);
            pr = key_index.probe(ksv, out.size(), get_key);
            if (pr.found) return false;
          }
        }
      } else {
        pr = key_index.probe(ksv, out.size(), get_key);
        if (pr.found) return false;
      }
      if (p >= end) return false;
      if (*p != ':') {
        skip_ws();
        if (p >= end || *p != ':') return false;
      }
      ++p;
      if (p < end && *p == ' ')
        ++p;
      else
        skip_ws();
      std::string_view vsv;
      if (!scan_plain_string(vsv)) return false;
      const std::size_t idx = out.size();
      auto& entry = out.entries().emplace_back();
      entry.first.assign(ksv.data(), ksv.size());
      entry.second.assign(vsv.data(), vsv.size());
      if (!strictly_sorted) key_index.on_insert(idx, pr, get_key);
      skip_ws();
      if (p >= end) return false;
      if (*p == ',') {
        ++p;
        skip_ws();
        continue;
      }
      if (*p == '}') {
        ++p;
        return true;
      }
      return false;
    }
  }

  template <class Obj>
  HOSQ_ALWAYS_INLINE auto parse_object(Obj& obj, std::size_t depth) -> bool {
    if (depth >= MaxDepth || p >= end || *p != '{') return false;
    ++p;
    skip_ws();
    auto tup = ::hosq::detail::as_tuple(obj);
    constexpr std::size_t kCount = std::tuple_size_v<decltype(tup)>;
    constexpr std::uint64_t required_mask =
        [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
      std::uint64_t m = 0;
      ((m |=
        (::hosq::detail::IsOmitAbsentField<
             std::remove_cvref_t<std::tuple_element_t<I, decltype(tup)>>>::value
             ? std::uint64_t{0}
             : (std::uint64_t{1} << I))),
       ...);
      return m;
    }(std::make_index_sequence<kCount>{});

    if (p < end && *p == '}') {
      ++p;
      return required_mask == 0;
    }

    // Declaration-order fast path: match literal "\"key\":" directly.
    std::uint64_t seen = 0;
    bool ordered_ok = true;
    const char* resume_p = p;
    [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
      auto step_ordered = [&]<std::size_t Idx>() -> bool {
        auto& entry = std::get<Idx>(tup);
        using Raw = std::remove_cvref_t<decltype(entry)>;
        if constexpr (Idx > 0) {
          skip_ws();
          if (p >= end || *p != ',') {
            ordered_ok = false;
            return false;
          }
          ++p;
          skip_ws();
        }
        resume_p = p;
        static constexpr auto key = Raw::key_literal;
        static constexpr auto pat = []() -> auto {
          std::array<char, key.size() + 3> b{};
          b[0] = '"';
          std::copy_n(key.data(), key.size(), b.data() + 1);
          b[key.size() + 1] = '"';
          b[key.size() + 2] = ':';
          return b;
        }();
        if (static_cast<std::size_t>(end - p) < pat.size() ||
            std::memcmp(p, pat.data(), pat.size()) != 0) {
          ordered_ok = false;
          return false;
        }
        p += pat.size();
        if (p < end && *p == ' ')
          ++p;
        else
          skip_ws();
        using ValElem = typename Raw::value_type;
        if (!parse_elem_storage<typename ValElem::decoder_type>(*entry,
                                                                depth + 1)) {
          ordered_ok = false;
          p = end;  // signal hard error
          return false;
        }
        seen |= (std::uint64_t{1} << Idx);
        return true;
      };
      (void)(step_ordered.template operator()<I>() && ...);
    }(std::make_index_sequence<kCount>{});

    if (ordered_ok) [[likely]] {
      skip_ws();
      if (p < end && *p == '}') [[likely]] {
        ++p;
        return true;
      }
      return false;
    }
    if (p == end) return false;
    p = resume_p;

    // General unordered key-dispatch continuation from `seen`.
    for (;;) {
      std::string_view ksv;
      if (!scan_plain_string(ksv)) return false;
      if (p >= end) return false;
      if (*p != ':') {
        skip_ws();
        if (p >= end || *p != ':') return false;
      }
      ++p;
      if (p < end && *p == ' ')
        ++p;
      else
        skip_ws();

      bool matched = false;
      bool field_ok = false;
      [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
        auto try_one = [&]<std::size_t Idx>() -> bool {
          auto& entry = std::get<Idx>(tup);
          using Raw = std::remove_cvref_t<decltype(entry)>;
          if (ksv != Raw::key_literal.view()) return false;
          matched = true;
          if ((seen & (std::uint64_t{1} << Idx)) != 0) return true;
          seen |= (std::uint64_t{1} << Idx);
          using ValElem = typename Raw::value_type;
          field_ok = parse_elem_storage<typename ValElem::decoder_type>(
              *entry, depth + 1);
          return true;
        };
        (void)(try_one.template operator()<I>() || ...);
      }(std::make_index_sequence<kCount>{});
      if (!matched || !field_ok) return false;

      skip_ws();
      if (p >= end) return false;
      if (*p == ',') {
        ++p;
        skip_ws();
        continue;
      }
      if (*p == '}') {
        ++p;
        return (seen & required_mask) == required_mask;
      }
      return false;
    }
  }
};

}  // namespace json_direct_detail

template <std::size_t Depth, json::InputPadding Padding,
          json::WhitespaceMode Mode, FrameStorage StorageMode>
template <class T>
auto EntryInput<json::FastReader<Depth, Padding, Mode, StorageMode>>::
    try_decode_document(Reader&, typename Reader::state_type&,
                        std::string_view in, T& out) const -> bool {
  if constexpr (std::same_as<
                    T, ::hosq::Elem<::hosq::decode::dom | ::hosq::store::assign,
                                    ::hosq::encode::dom>>) {
    if (!::hosq::detail::use_fast_paths || in.empty() ||
        in.size() >= (std::size_t{1} << 31) || Depth == 0 ||
        !Reader::is_round_to_nearest())
      return false;
    const char* p = in.data();
    const char* const e = p + in.size();
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    if (p == e || (*p != '{' && *p != '[')) return false;
    const bool root_is_obj = (*p == '{');
    ++p;
    const auto remaining = static_cast<std::size_t>(e - p);
    ::hosq::detail::DomData data;
    const std::size_t arena_len = remaining + 16;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    data.arena.resize_and_overwrite(
        arena_len,
        [src = p, remaining](char* dst, std::size_t) noexcept -> std::size_t {
          std::memcpy(dst, src, remaining);
          std::memset(dst + remaining, 0, 16);
          return remaining + 16;
        });
#else
    data.arena.reserve(arena_len);
    data.arena.assign(p, remaining);
    data.arena.append(16, '\0');
#endif
    data.nodes.reserve(remaining / 6 + 16);
    char* const base = data.arena.data();
    char* cur = base;
    json_dom_detail::DirectJsonDomParser<Reader> parser{
        .data = &data,
        .base = base,
        .end = base + remaining,
        .max_depth = std::min<std::size_t>(128, Depth)};
    if (parser.run(cur, root_is_obj) && parser.skip_ws_ptr(cur) == parser.end) {
      data.nodes.set_size_unchecked(parser.node_count);
      data.nodes[0].next_sibling = ::hosq::detail::kDomNullIdx;
      out.value() = ::hosq::detail::DomInternalAccess::make(std::move(data));
      return true;
    }
    return false;
  }
  // Let single-field record-array schemas (e.g., HosqDoc) use the existing
  // FastReader projection/ordered-entry fast path.
  constexpr bool is_single_array_root = []() consteval -> bool {
    if constexpr (!::hosq::detail::ObjectSchemaT<T>) {
      return false;
    } else {
      using Tuple = decltype(::hosq::detail::as_tuple(std::declval<T&>()));
      if constexpr (std::tuple_size_v<Tuple> != 1) {
        return false;
      } else {
        using Entry = std::remove_cvref_t<std::tuple_element_t<0, Tuple>>;
        using Storage = typename Entry::value_type::storage_type;
        return ::hosq::detail::is_specialization_v<Storage, std::vector>;
      }
    }
  }();
  if constexpr (is_single_array_root ||
                !json_direct_detail::IsDirectObject<T>::value) {
    return false;
  } else {
    // Short decimals use hardware division only under round-to-nearest.
    if (!Reader::is_round_to_nearest()) [[unlikely]]
      return false;
    json_direct_detail::DirectJsonParser<Depth> parser{in.data(),
                                                       in.data() + in.size()};
    parser.skip_ws();
    if (parser.parse_object(out, 0)) {
      parser.skip_ws();
      if (parser.p == parser.end) return true;
    }
    out = T{};
    return false;
  }
}

}  // namespace hosq::ext
