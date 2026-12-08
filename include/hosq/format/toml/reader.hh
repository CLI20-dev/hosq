#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "hosq/bytes_view.hh"
#include "hosq/detail/as_tuple.hh"
#include "hosq/detail/conversion/number_parse.hh"
#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/detail/conversion/temporal.hh"
#include "hosq/detail/conversion/utf8.hh"
#include "hosq/element.hh"
#include "hosq/entry.hh"
#include "hosq/error.hh"
#include "hosq/format/toml/string_codec.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline/detail/typed_pipeline_traits.hh"
#include "hosq/pipeline/dom.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/typed_containers.hh"
#include "hosq/pipeline/typed_decode.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/token.hh"
#include "hosq/value_types.hh"
#include "hosq/view.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::toml {

// TOML 1.0.0. A structural index reconciles dotted keys and out-of-order table
// declarations before exposing the ordinary HOSQ token traversal. Scalar text
// remains a span of the caller's input; no general-purpose value DOM is built.
template <std::size_t MaxDepth = 64>
class Reader : public ReaderBase<Reader<MaxDepth>> {
  using Scalar =
      std::variant<std::monostate, std::int64_t, std::uint64_t, double, bool>;
  static constexpr std::size_t absent = std::numeric_limits<std::size_t>::max();
  static constexpr std::size_t kIndexThreshold = 32;
  friend struct ::hosq::ext::DecodeDom<Reader>;

  // Keep the token and wire scalar together across token replay. The payload
  // points into the container or member arena, or is the scalar source offset.
  struct Node {
    Token token{.offset = 0, .length = 0, .type = TokenType::End, .context = 0};
    Scalar scalar;
    std::size_t payload = 0;
    std::size_t next_sibling = absent;
    bool is_member = false;
    // For an owned TOML string, the validated content span can be copied
    // verbatim unless the lexer encountered an escape or CRLF normalization.
    bool verbatim_string = false;
  };

  struct Container {
    std::size_t first_child = absent;
    std::size_t last_child = absent;
    std::size_t child_count = 0;
    // A lazily populated open-addressing index for wide tables.
    std::size_t child_index = absent;
    std::size_t end = 0;
    bool defined = false;
    bool explicit_header = false;
    bool sealed = false;
    bool array_of_tables = false;
  };

  struct Member {
    std::string key;
    std::size_t source{};
    std::size_t value{};
  };

  struct KeyPart {
    Token token{};
    std::string name;
    std::size_t source = 0;
  };

  // Most assignments are a single bare or quoted key. Keep that component
  // inline; only genuinely dotted paths need storage beyond it.
  struct KeyPath {
    KeyPart first{};
    std::vector<KeyPart> rest;
    bool has_first = false;

    void push_back(KeyPart part);

    [[nodiscard]] auto size() const -> std::size_t;

    [[nodiscard]] auto operator[](std::size_t i) const -> const KeyPart&;

    [[nodiscard]] auto back() const -> const KeyPart&;
  };

  struct Event {
    std::size_t node;
    TokenType type;
  };

  enum class FlatPhase : unsigned char {
    root_begin,
    root_key,
    root_value,
    group_value,
    row_begin,
    row_key,
    row_value,
    inline_first,
    inline_tail,
    inline_key,
    inline_member,
    inline_value,
    array_first,
    array_tail,
    root_end,
    done,
  };

  struct FlatCursor {
    FlatPhase phase = FlatPhase::root_begin;
    FlatPhase after_array = FlatPhase::root_key;
    std::size_t value_start = 0;
    std::size_t first_header = 0;
    std::size_t inline_group = absent;
    std::uint64_t seen_root = 0;
    std::uint64_t seen_row = 0;
    bool active = false;
    bool is_key = false;
    bool single_pass = false;
    bool direct_store = false;
    bool next_is_group = false;
    bool verbatim_string = false;
    bool allow_quoted_keys = false;
    bool quoted_key = false;
    // The lookup that set the seen bit also identified the tuple handler.
    // Preserve its original token span independently of the published token.
    std::uint8_t stream_key_index = 64;
    std::size_t stream_key_offset = 0;
    std::size_t stream_key_length = 0;
  };

  using KeyLookup = auto (*)(std::string_view) noexcept -> std::size_t;

 public:
  using input_type = std::string_view;

  struct state_type {
    std::string_view input;
    std::size_t pos = 0;
    bool started = false;
    Token token{.offset = 0, .length = 0, .type = TokenType::End, .context = 0};
    Scalar scalar;
    std::uint8_t binary_subtype = 0;
    std::uint8_t scalar_marker = 0;
    mutable ::hosq::detail::ErrorInfo failure = ::hosq::detail::ErrorInfo::ok();
    std::vector<Node> nodes;
    std::vector<Container> containers;
    std::vector<Member> members;

    auto container(std::size_t node) -> Container&;

    auto container(std::size_t node) const -> const Container&;

    auto member_data(std::size_t node) const -> const Member&;

    std::vector<std::vector<std::size_t>> child_indices;
    std::vector<Event> events;
    std::size_t cursor = 0;
    std::size_t current = absent;
    bool dom_direct = false;
    FlatCursor flat;
    std::span<const std::string_view> stream_root_keys;
    std::span<const std::string_view> stream_row_keys;
    std::string_view stream_collection_key;
    KeyLookup stream_find_root_key = nullptr;
    KeyLookup stream_find_row_key = nullptr;
    std::size_t stream_collection_index = absent;

    struct Checkpoint {
      std::size_t cursor = 0;
      std::size_t current = absent;
      std::size_t pos = 0;
      FlatCursor flat{};
      Token token{};
      Scalar scalar{};
    };

    auto checkpoint() const -> Checkpoint;

    void rollback(Checkpoint c);
  };

  void reset(state_type& s, input_type in) const;

  [[nodiscard]] auto current_token(const state_type& s) const -> const Token&;

  [[nodiscard]] auto input(const state_type& s) const -> BytesView;

  void report_error(const state_type& s, Error e) const;

  void clear_error(const state_type& s) const noexcept;

  [[nodiscard]] auto error(const state_type& s) const -> Error;

  auto read_semantic(const state_type& s, SemanticNumber& output) const -> bool;

  auto read_semantic(const state_type& s, bool& output) const -> bool;

  auto read_semantic(const state_type& s, std::nullptr_t&) const -> bool;

 private:
  static void report_error_info(const state_type& s,
                                ::hosq::detail::ErrorInfo error);

  static auto fail(state_type& s, ErrorCode code, std::string_view why) -> bool;

  static void scalar_token(state_type& s, std::size_t start,
                           ::hosq::detail::NativeContext context);
  // Preserve TOML syntax error precedence after an early typed error without
  // validating the whole syntax twice on any successful streamed document.
  [[nodiscard]] HOSQ_COLD_NOINLINE auto native_error_on_failed_stream(
      const state_type& s) const -> Error;

 public:
  auto next_token_impl(state_type& s) const -> bool;

  // Preserve the quote kind and multiline syntax for an explicit conversion.
  auto read_string_source(const state_type& s, std::string_view& output) const
      -> bool;

  // Owned semantic strings resolve escapes and multiline continuations. The
  // borrowed decode::string_view API deliberately retains original raw bytes.
  auto read_string(const state_type& s, std::string& output) const -> bool;

  auto read_semantic(const state_type& s, LocalDateValue& output) const -> bool;

  auto read_semantic(const state_type& s, LocalTimeValue& output) const -> bool;

  auto read_semantic(const state_type& s, LocalDateTimeValue& output) const
      -> bool;

  auto read_semantic(const state_type& s, OffsetDateTimeValue& output) const
      -> bool;

  // An Instant is an explicit conversion of an offset date-time. A local
  // wall-clock value does not identify a point on the Unix time line.
  auto read_semantic(const state_type& s, InstantValue& output) const -> bool;

  // Constant schema keys compare decoded names. decode::string_view continues
  // to expose borrowed raw key/value bytes, consistent with the JSON API.
  template <class Scan, class Deferred, StringLiteral... Keys, class... Fns>
  auto match_const_key(state_type& s,
                       std::tuple<meta::Handler<Keys, Fns>...>& handlers, Scan&&,
                       Deferred) const -> bool;

  // Initialize streaming for the supplied flat schema without decoding any
  // values.
  auto prepare_flat_inline_stream(state_type& s, input_type input,
                                  std::span<const std::string_view> root_keys,
                                  std::span<const std::string_view> row_keys,
                                  std::string_view collection_key,
                                  bool direct_store = true) const -> bool;

  // A small prefix discriminator keeps the existing AoT path (its tables
  // are open to later declarations). Do not scan the named inline array or
  // pre-validate the rest of a candidate stream.
  auto prepare_ordinary_stream(state_type& s, input_type input,
                               std::span<const std::string_view> root_keys,
                               std::span<const std::string_view> row_keys,
                               std::string_view collection_key) const -> bool;

  template <class RootKeys, class RowKeys, bool AllowQuotedKeys = false>
  auto prepare_ordinary_stream(state_type& s, input_type input,
                               std::string_view collection_key) const -> bool;

  // Preflight the full wire before any user type is constructed. This proof
  // covers flat root assignments and one group of flat tables. No
  // scalar nodes or event offsets survive this check. Anything else uses the
  // ordinary parser, even when this is a valid TOML document.
  auto prepare_flat_document(state_type& s, input_type in) const -> bool;

 private:
  static auto finish_flat_preflight(state_type& s, input_type in) -> bool;

  static auto prepare_aot_document(state_type& s, input_type in) -> bool;

  static auto preflight_flat_key(state_type& scan, auto& keys,
                                 std::size_t& count) -> bool;

  static auto preflight_flat_array(state_type& scan) -> bool;

  static auto preflight_inline_row(state_type& scan) -> bool;

  static auto prepare_inline_document(state_type& s, input_type in) -> bool;

 public:
  [[nodiscard]] auto stream_collection_pending(const state_type& s) const
      -> bool;

  template <class Result>
  auto try_read_flat_array(state_type& s, Result& out) const -> bool;

 private:
  struct ArrayInteger {
    std::size_t end = absent;
    std::int64_t value = 0;
  };

  // These exceptional grammar paths touch only a private cursor. Passing the
  // active reader state through them would hide the hot loop's scalar state.
  HOSQ_COLD_NOINLINE static auto local_array_integer_slow(std::string_view input,
                                                          std::size_t start)
      -> ArrayInteger;

  HOSQ_COLD_NOINLINE static auto local_array_whitespace_slow(
      std::string_view input, std::size_t start) -> std::size_t;

  // Match JSON's dynamic typed collect boundary: pointer-local iteration,
  // lexical output references in a visible/inlined helper, and one token
  // publication. TOML keeps its lexical delimiters and nondecimal fallback.
  template <class T>
  static HOSQ_ALWAYS_INLINE auto try_parse_local_typed_integer(
      const char* first, const char* end, std::string_view input, T& out,
      const char*& parsed_end) -> bool;

  static HOSQ_ALWAYS_INLINE auto skip_local_typed_array_space(
      const char*& p, const char* end, std::string_view input) -> bool;

  template <class Result>
  static HOSQ_ALWAYS_INLINE auto read_inline_numbers(state_type& state,
                                                     Result& out) -> bool;

  template <bool Stream, class Result>
  auto read_flat_array_impl(state_type& s, Result& out) const -> bool;

 public:
  struct InlineKey {
    std::size_t start, value, index;
  };

  template <StringLiteral Key>
  static auto inline_key(state_type& s, InlineKey& out) -> bool;

  template <StringLiteral Key>
  auto try_read_const_member(state_type& s) const -> bool;

  auto try_end_inline_object(state_type& s) const -> bool;

  // Lex, unescape, and construct an exact builtin string field in one pass.
  // Nonmatches leave the cursor untouched and take the normal decoder path.
  template <StringLiteral Key, class Store>
  auto try_read_inline_string(state_type& s, Store&& store) const -> bool;

  template <class Store>
  auto try_read_matched_inline_string(state_type& s, Store&& store) const
      -> bool;

 private:
  template <class Store>
  static auto try_read_inline_string_value(state_type& s, std::size_t start,
                                           Store&& store) -> bool;

 public:
  template <class Store>
  auto try_read_flat_plain_string(state_type& s, Store&& store) const -> bool;

 private:
  static constexpr auto bare_stream_key_char(unsigned char c) -> bool;

  static auto flat_key(state_type& s) -> std::string_view;

  static auto flat_header(state_type& s) -> std::string_view;

  // Combine the scan and conversion for the bounded subset of plain decimal
  // integers. Unusual integer syntax and all other scalars share parse_leaf.
  template <bool Decode>
  static auto flat_decimal(std::string_view in, std::size_t& position,
                           std::int64_t& out) -> bool;

  // Combine the validation and accumulation of common TOML signed decimals
  // (all 19 significant digits), avoiding the generic scalar classifier for
  // values above 9 digits. Checked delimiter/leading-zero/overflow conditions
  // leave the input position untouched on decline.
  static auto stream_decimal(std::string_view in, std::size_t& pos,
                             std::int64_t& decoded) -> bool;

  // TOML's ordinary decimal floats use the JSON number grammar, with an
  // optional leading '+'. Keep integer tokens distinct, and leave underscores,
  // non-finite spellings, range failures, and diagnostics to parse_leaf.
  static auto plain_real(const char* first, const char* end, double& number,
                         const char*& next) -> bool;

  template <bool Decode = true>
  static auto flat_scalar(state_type& s) -> bool;

  // Unsupported syntax after a prefix of sealed lexical members need not
  // re-run the typed prefix. Keep the last emitted token as a boundary,
  // build just the ordinary syntax index on the cold path, and continue at
  // the next event. If indexing reports syntax failure, do not resume.
  HOSQ_COLD_NOINLINE auto resume_indexed_after(state_type& s, Token last) const
      -> bool;

  template <class Metadata>
  static auto stream_key_lookup(std::string_view key) noexcept -> std::size_t;

  static auto track_stream_key(state_type& s, std::string_view key, bool root)
      -> bool;

  HOSQ_ALWAYS_INLINE static auto advance_horizontal(std::string_view in,
                                                    std::size_t pos)
      -> std::size_t;

  // Scan the bare key and its assignment delimiter without publishing
  // intermediate cursor positions or crossing the general whitespace scanner.
  // A nonmatch lets the ordinary reader supply full syntax and diagnostics.
  HOSQ_ALWAYS_INLINE static auto flat_stream_assignment(state_type& s,
                                                        std::size_t pos,
                                                        bool root) -> bool;

  static auto flat_next(state_type& s) -> bool;

  template <class Value, class Parse>
  auto read_temporal(const state_type& s, Value& output,
                     detail::TemporalKind kind, Parse parse) const -> bool;

  static auto at(const state_type& s, char c) -> bool;

  static auto make_container(state_type& s, TokenType type, std::size_t offset)
      -> std::size_t;

  static void append_child(state_type& s, std::size_t parent, std::size_t child);

  static auto hash_key(std::string_view name) noexcept -> std::size_t;

  static void index_insert(const state_type& s, std::vector<std::size_t>& idx,
                           std::size_t id) noexcept;

  static void rebuild_index(state_type& s, std::size_t object,
                            std::size_t buckets);

  static auto member(const state_type& s, std::size_t object,
                     std::string_view name) -> std::size_t;

  static auto attach(state_type& s, std::size_t object, const KeyPart& key,
                     std::size_t value) -> std::size_t;

  static auto table_child(state_type& s, std::size_t parent, const KeyPart& key,
                          bool dotted) -> std::size_t;

  static auto declare_table(state_type& s, const KeyPath& path, bool array,
                            std::size_t start) -> std::size_t;

  static auto assignment(state_type& s, std::size_t object, std::size_t depth)
      -> bool;

  static auto index_events(state_type& s, std::size_t node, std::size_t depth)
      -> bool;

  static void whitespace(state_type& s, bool lines);

  static auto comment(state_type& s) -> bool;

  static auto line_end(state_type& s) -> bool;

  static auto string(state_type& s, std::string* decoded = nullptr,
                     bool is_key = false, bool* verbatim = nullptr) -> bool;

  static auto key_path(state_type& s, KeyPath& parts) -> bool;

  static auto number_form(std::string_view text) -> int;

  static auto datetime(std::string_view text) -> bool;

  // Plain decimal integers can use the conversion as their digit check.
  // Leave leading zeroes, underscores, suffixes, and overflows to the
  // ordinary grammar so acceptance and error precedence are unchanged.
  static auto plain_decimal(std::string_view text, std::int64_t& number) -> bool;

  static constexpr auto scalar_delimiter(char ch) -> bool;

  static auto parse_leaf(state_type& s, std::size_t start,
                         bool* verbatim = nullptr) -> bool;

  static auto parse_value(state_type& s, std::size_t depth) -> std::size_t;
};

}  // namespace hosq::toml

namespace hosq {

template <std::size_t N>
struct ReaderTraits<toml::Reader<N>> {
  using direct_collect_reader = toml::Reader<N>;
  static constexpr Format format = Format::toml;
  static constexpr bool is_binary_format = false;
};

namespace detail {

template <std::size_t N>
struct ReaderErrorAccess<toml::Reader<N>> {
  template <class State>
  static auto get(const toml::Reader<N>&, const State& state) -> ErrorState;

  template <class State>
  static void report(const toml::Reader<N>&, const State& state,
                     ErrorInfo error);
};

}  // namespace detail

namespace ext {

template <std::size_t N>
struct DecodeNumber<toml::Reader<N>> {
  template <class T, class Context>
  auto operator()(const ScalarView&, const Context& ctx) const -> T;
};

template <std::size_t N>
struct DecodeNumberInto<toml::Reader<N>> {
  template <class T, class Context>
  void operator()(const ScalarView& view, const Context& ctx) const;
};

template <std::size_t N>
struct DecodeBoolean<toml::Reader<N>> {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx) const -> bool;
};

template <std::size_t N>
struct DecodeStringView<toml::Reader<N>> {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx) const
      -> std::string_view;
};

// Use the fully validated structural index to avoid a second scalar pipeline
// dispatch for every plain typed integer array element. All other pipelines,
// and input/type/range errors, use the ordinary reader unchanged.
template <std::size_t N>
struct DecodeSemanticScalar<toml::Reader<N>> {
  using Reader = toml::Reader<N>;

  template <class View, class Context, class T>
  auto operator()(const View&, const Context& ctx, T& output) const -> bool;

  template <class T, bool Floating, class Context>
  auto decode_typed_number(const ScalarView&, const Context& ctx, T& out) const
      -> bool;

  template <class Elem, class Result>
  static auto try_read_typed_array(Reader& reader,
                                   typename Reader::state_type& s, Result& out)
      -> bool;
};

template <std::size_t N>
struct DecodeDom<toml::Reader<N>> {
  using Reader = toml::Reader<N>;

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

 private:
  static auto capture(Reader& reader, typename Reader::state_type& s,
                      std::size_t max_depth) -> Dom;
};

// Opt in only constant unordered fields with exact built-in value pipelines.
// In particular, cursor-observing callbacks never see the replay state.
template <class T>
struct TomlFlatCollection : std::false_type {};

template <auto Scan, auto Collect, auto Store>
struct TomlFlatCollection<Pipeline<Scan, Collect, Store>> {
  static constexpr bool preflight_table_arrays = true;

  template <class C>
  struct CollectInfo : std::false_type {};

  template <auto P>
  struct CollectInfo<decode::detail::CollectImpl<P>> {
    using C = decode::detail::CollectImpl<P>;
    using row = typename C::container_type::value_type;
    static constexpr bool value = []() -> bool {
      if constexpr (detail::AsNamedEntryTupleT<row>)
        return std::same_as<
            typename C::pipeline_type,
            std::remove_cvref_t<decltype(scan::object | decode::to<row>)>>;
      return false;
    }();
  };

  using info = CollectInfo<std::remove_cvref_t<decltype(Collect)>>;
  static constexpr bool value =
      std::same_as<std::remove_cvref_t<decltype(Scan)>,
                   scan::detail::ScanArray> &&
      std::same_as<std::remove_cvref_t<decltype(Store)>,
                   store::detail::AssignImpl> &&
      info::value;
};

// A Field containing types::Array<Elem<object|to<Row>|assign>> stores
// vector<Row>. Let its own typed step perform the once-store.
template <auto Array, auto Store>
struct TomlFlatCollection<Pipeline<Array, Store>> {
  static constexpr bool preflight_table_arrays = false;

  template <class>
  struct TypedInfo : std::false_type {};

  template <class E>
  struct TypedInfo<decode::detail::TypedArrayImpl<E>> {
    using row = typename E::storage_type;
    static constexpr bool value = []() -> auto {
      if constexpr (detail::ObjectSchemaT<row>)
        return std::same_as<
            typename E::decoder_type,
            std::remove_cvref_t<decltype(scan::object | decode::to<row> |
                                         store::assign)>>;
      else
        return false;
    }();
  };

  using info = TypedInfo<std::remove_cvref_t<decltype(Array)>>;
  static constexpr bool value =
      info::value && std::same_as<std::remove_cvref_t<decltype(Store)>,
                                  store::detail::OnceImpl>;
};
template <class Pipe>
inline constexpr bool toml_flat_builtin =
    detail::IsOwnedTypedStringPipeline<Pipe>::value ||
    detail::TypedNumArrayPipelineInfo<Pipe>::value ||
    detail::TypedNumScalarPipeInfo<Pipe>::value ||
    std::same_as<
        Pipe, std::remove_cvref_t<decltype(scan::scalar | decode::typed_boolean |
                                           store::once)>> ||
    std::same_as<Pipe, std::remove_cvref_t<decltype(scan::scalar |
                                                    decode::number<double> |
                                                    store::assign)>>;

template <class Pipe>
struct TomlFlatOnce : std::false_type {};

template <auto S, auto N>
struct TomlFlatOnce<Pipeline<S, N, store::detail::OnceImpl{}>>
    : std::bool_constant<detail::TypedNumScalarPipeInfo<
          Pipeline<S, N, store::detail::AssignImpl{}>>::value> {};

template <class Field, bool Root>
consteval auto toml_flat_field() -> bool;

template <class Field>
consteval auto toml_flat_collection_field() -> bool;

template <class T>
consteval auto toml_flat_schema() -> bool;

template <std::size_t N>
struct EntryInput<toml::Reader<N>> {
  using Reader = toml::Reader<N>;

  template <class T>
  auto try_decode_document(Reader&, typename Reader::state_type&,
                           std::string_view in, T& out) const -> bool;

  template <class T>
    requires(toml_flat_schema<T>())
  auto prepare_document(Reader& reader, typename Reader::state_type& s,
                        std::string_view in) const -> bool;

  template <class T>
    requires(::hosq::detail::ElemT<T> &&
             std::same_as<typename T::storage_type, Dom>)
  auto prepare_document(Reader&, typename Reader::state_type& s,
                        std::string_view in) const -> bool;

  template <StringLiteral Key, class Value>
    requires(
        detail::IsOwnedTypedStringPipeline<typename Value::decoder_type>::value)
  auto decode(Value& value, Reader& reader, typename Reader::state_type& s) const
      -> bool;

  // Try the declaration-order prefix of an inline row. A key mismatch leaves
  // that member unread so generic key dispatch can resume without replaying
  // stores.
  template <class... Entries, class Fallback>
    requires((detail::ConstKeyEntryT<Entries> && ...))
  HOSQ_ALWAYS_INLINE auto decode_ordered_entries(
      std::tuple<Entries&...>& entries, Reader& reader,
      typename Reader::state_type& s, Fallback&, std::size_t* prefix) const
      -> bool;

  // The key has already been consumed by the named-member dispatcher.
  template <class Value>
    requires(
        TomlFlatCollection<typename Value::decoder_type>::value ||
        detail::IsOwnedTypedStringPipeline<typename Value::decoder_type>::value)
  auto decode_named_match(Value& value, Reader& reader,
                          typename Reader::state_type& s) const -> bool;
};

}  // namespace ext

static_assert(ReaderConcept<toml::Reader<>>);

}  // namespace hosq

namespace hosq::ext {

template <std::size_t Depth>
struct UnescapeString<toml::Reader<Depth>, Format::toml> {
  template <class Context>
  auto operator()(std::string input, const Context& ctx) const -> std::string;
};

}  // namespace hosq::ext

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::toml {

template <std::size_t MaxDepth>
auto Reader<MaxDepth>::current_token(const state_type& s) const -> const Token& {
  return s.token;
}

template <std::size_t MaxDepth>
auto Reader<MaxDepth>::input(const state_type& s) const -> BytesView {
  return BytesView::from_string_view(s.input);
}

template <std::size_t MaxDepth>
void Reader<MaxDepth>::report_error(const state_type& s, Error e) const {
  if (s.failure.is_ok()) s.failure = e;
}

template <std::size_t MaxDepth>
void Reader<MaxDepth>::clear_error(const state_type& s) const noexcept {
  s.failure = ::hosq::detail::ErrorInfo::ok();
}

template <std::size_t MaxDepth>
auto Reader<MaxDepth>::read_semantic(const state_type& s,
                                     SemanticNumber& output) const -> bool {
  if (s.failure) return false;
  bool numeric = false;
  if (s.token.type == TokenType::Scalar &&
      s.token.context ==
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::number)) {
    std::visit(
        [&](auto value) -> auto {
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

template <std::size_t MaxDepth>
auto Reader<MaxDepth>::read_semantic(const state_type& s, bool& output) const
    -> bool {
  if (s.failure) return false;
  if (s.token.type == TokenType::Scalar &&
      s.token.context ==
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::boolean)) {
    if (const auto* value = std::get_if<bool>(&s.scalar)) {
      output = *value;
      return true;
    }
  }
  report_error_info(
      s, {ErrorCode::type_mismatch, s.token.offset, "expected boolean scalar"});
  return false;
}

template <std::size_t MaxDepth>
auto Reader<MaxDepth>::read_semantic(const state_type& s, std::nullptr_t&) const
    -> bool {
  if (s.failure) return false;
  if (s.token.type == TokenType::Scalar &&
      s.token.context ==
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::null))
    return true;
  report_error_info(s,
                    {ErrorCode::type_mismatch, s.token.offset, "expected null"});
  return false;
}

template <std::size_t MaxDepth>
void Reader<MaxDepth>::report_error_info(const state_type& s,
                                         ::hosq::detail::ErrorInfo error) {
  if (s.failure.is_ok()) s.failure = error;
}

template <std::size_t MaxDepth>
auto Reader<MaxDepth>::fail(state_type& s, ErrorCode code, std::string_view why)
    -> bool {
  if (s.failure.is_ok()) s.failure = ::hosq::detail::ErrorInfo{code, s.pos, why};
  s.token = {s.pos, 0, TokenType::Error, 0};
  return false;
}

template <std::size_t MaxDepth>
void Reader<MaxDepth>::scalar_token(state_type& s, std::size_t start,
                                    ::hosq::detail::NativeContext context) {
  s.token = {start, s.pos - start, TokenType::Scalar,
             static_cast<std::uint8_t>(context)};
}

}  // namespace hosq::toml

namespace hosq::ext {

template <std::size_t N>
template <class T, class Context>
auto DecodeNumber<toml::Reader<N>>::operator()(const ScalarView&,
                                               const Context& ctx) const -> T {
  auto& s = ctx.reader_state();
  T out{};
  bool numeric = false;
  bool fits = false;
  if (s.token.context ==
      static_cast<std::uint8_t>(::hosq::detail::NativeContext::number)) {
    std::visit(
        [&](auto v) -> auto {
          using V = decltype(v);
          if constexpr (std::same_as<V, std::int64_t> ||
                        std::same_as<V, std::uint64_t> ||
                        std::same_as<V, double>) {
            numeric = true;
            if constexpr (std::integral<T> && std::integral<V>) {
              fits = std::in_range<T>(v);
            } else if constexpr (std::integral<T>) {
              const double upper =
                  std::ldexp(1.0, std::numeric_limits<T>::digits);
              const double lower = std::is_signed_v<T> ? -upper : 0.0;
              fits = std::isfinite(v) && std::trunc(v) == v && v >= lower &&
                     v < upper;
            } else {
              fits =
                  !std::isfinite(static_cast<double>(v)) ||
                  (static_cast<long double>(v) >=
                       -std::numeric_limits<T>::max() &&
                   static_cast<long double>(v) <= std::numeric_limits<T>::max());
            }
            if (fits) out = static_cast<T>(v);
          }
        },
        s.scalar);
  }
  if (!numeric || !fits)
    ::hosq::detail::report_reader_error(
        ctx.reader(), s,
        {numeric ? ErrorCode::out_of_range : ErrorCode::type_mismatch,
         s.token.offset, "expected representable number"});
  return out;
}

template <std::size_t N>
template <class T, class Context>
void DecodeNumberInto<toml::Reader<N>>::operator()(const ScalarView& view,
                                                   const Context& ctx) const {
  auto value = DecodeNumber<toml::Reader<N>>{}.template operator()<T>(view, ctx);
  if (::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()).is_ok())
    ctx.value() = value;
}

template <std::size_t N>
template <class Context>
auto DecodeBoolean<toml::Reader<N>>::operator()(const ScalarView&,
                                                const Context& ctx) const
    -> bool {
  auto& s = ctx.reader_state();
  if (s.token.context ==
      static_cast<std::uint8_t>(::hosq::detail::NativeContext::boolean))
    return std::get<bool>(s.scalar);
  ::hosq::detail::report_reader_error(
      ctx.reader(), s,
      {ErrorCode::type_mismatch, s.token.offset, "expected boolean"});
  return false;
}

template <std::size_t N>
template <class Context>
auto DecodeStringView<toml::Reader<N>>::operator()(const ScalarView&,
                                                   const Context& ctx) const
    -> std::string_view {
  auto& s = ctx.reader_state();
  if (s.token.context ==
      static_cast<std::uint8_t>(::hosq::detail::NativeContext::string))
    return s.input.substr(s.token.offset, s.token.length);
  ::hosq::detail::report_reader_error(
      ctx.reader(), s,
      {ErrorCode::type_mismatch, s.token.offset, "expected string"});
  return {};
}

}  // namespace hosq::ext

namespace hosq::toml {

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::preflight_flat_key(state_type& scan, auto& keys,
                                                 std::size_t& count) -> bool {
  const auto key = flat_key(scan);
  if (key.empty() || count == keys.size()) return false;
  for (std::size_t i = 0; i < count; ++i) {
    if (keys[i] == key) return false;
  }
  keys[count++] = key;
  whitespace(scan, false);
  if (!at(scan, '=')) return false;
  ++scan.pos;
  whitespace(scan, false);
  return !scan.failure;
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::KeyPath::push_back(KeyPart part) {
  if (!has_first) {
    first = std::move(part);
    has_first = true;
  } else {
    rest.push_back(std::move(part));
  }
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::KeyPath::size() const -> std::size_t {
  return has_first ? rest.size() + 1 : 0;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::KeyPath::operator[](std::size_t i) const
    -> const KeyPart& {
  return i == 0 ? first : rest[i - 1];
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::KeyPath::back() const -> const KeyPart& {
  return rest.empty() ? first : rest.back();
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::state_type::container(std::size_t node)
    -> Container& {
  return containers[nodes[node].payload];
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::state_type::container(std::size_t node) const
    -> const Container& {
  return containers[nodes[node].payload];
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::state_type::member_data(std::size_t node) const
    -> const Member& {
  return members[nodes[node].payload];
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::state_type::checkpoint() const -> Checkpoint {
  return {.cursor = cursor,
          .current = current,
          .pos = pos,
          .flat = flat,
          .token = token,
          .scalar = scalar};
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::state_type::rollback(Checkpoint c) {
  cursor = c.cursor;
  current = c.current;
  pos = c.pos;
  flat = c.flat;
  token = c.token;
  scalar = c.scalar;
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::reset(state_type& s, input_type in) const {
  s = {};
  s.input = in;
  const auto invalid = detail::invalid_utf8_offset(in);
  if (invalid != in.size()) {
    s.failure = detail::ErrorInfo{.code = ErrorCode::invalid_utf8,
                                  .offset = invalid,
                                  .detail = "invalid TOML UTF-8"};
    return;
  }
  if (MaxDepth == 0) {
    fail(s, ErrorCode::depth_limit_exceeded, "TOML root depth");
    return;
  }
  s.nodes.reserve(in.size() / 16 + 8);
  s.events.reserve(in.size() / 8 + 8);
  make_container(s, TokenType::ObjectBegin, 0);
  s.container(0).defined = true;
  std::size_t table = 0;
  while (true) {
    whitespace(s, true);
    if (s.failure || s.pos == in.size()) break;
    if (at(s, '[')) {
      const auto start = s.pos++;
      const bool array = at(s, '[');
      if (array) ++s.pos;
      KeyPath path;
      if (!key_path(s, path)) return;
      if (!at(s, ']')) {
        fail(s, ErrorCode::unexpected_token, "unclosed TOML table header");
        return;
      }
      ++s.pos;
      if (array) {
        if (!at(s, ']')) {
          fail(s, ErrorCode::unexpected_token,
               "unclosed TOML array table header");
          return;
        }
        ++s.pos;
      }
      if (!line_end(s)) return;
      table = declare_table(s, path, array, start);
      if (table == absent) return;
    } else if (!assignment(s, table, 1) || !line_end(s))
      return;
  }
  if (s.failure) return;
  s.container(0).end = in.size();
  if (!index_events(s, 0, 1)) return;
  s.token = {0, 0, TokenType::End, 0};
  s.scalar = {};
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::error(const state_type& s) const -> Error {
  if (!s.flat.single_pass || !s.failure) return static_cast<Error>(s.failure);
  return native_error_on_failed_stream(s);
}

template <std::size_t MaxDepth>
HOSQ_COLD_NOINLINE inline auto Reader<MaxDepth>::native_error_on_failed_stream(
    const state_type& s) const -> Error {
  state_type indexed;
  reset(indexed, s.input);
  if (indexed.failure) return static_cast<Error>(indexed.failure);
  return static_cast<Error>(s.failure);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::next_token_impl(state_type& s) const -> bool {
  if (s.failure) return false;
  if (s.dom_direct) {
    if (!s.started) {
      s.started = true;
      s.token = {0, 0, TokenType::ObjectBegin, 0};
      return true;
    }
    const auto in = s.input;
    reset(s, in);
    if (s.failure) return false;
    if (!next_token_impl(s)) return false;
    return next_token_impl(s);
  }
  if (s.flat.active) {
    if (!s.flat.single_pass) return flat_next(s);
    const auto last = s.token;
    if (flat_next(s) && !s.failure) return true;
    return resume_indexed_after(s, last);
  }
  if (s.cursor == s.events.size()) {
    s.current = absent;
    s.token = {s.input.size(), 0, TokenType::End, 0};
    s.scalar = {};
    return true;
  }
  const auto e = s.events[s.cursor++];
  s.current = e.node;
  const auto& node = s.nodes[e.node];
  s.scalar = node.scalar;
  s.token = node.token;
  if (e.type == TokenType::ObjectEnd || e.type == TokenType::ArrayEnd)
    s.token = {s.container(e.node).end, 0, e.type, 0};
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_string_source(const state_type& s,
                                                 std::string_view& output) const
    -> bool {
  output = {};
  if (s.failure) return false;
  if ((!s.flat.active && s.current == absent) ||
      s.token.type != TokenType::Scalar ||
      s.token.context !=
          static_cast<std::uint8_t>(detail::NativeContext::string)) {
    detail::report_reader_error(
        *this, s,
        {ErrorCode::type_mismatch, s.token.offset, "expected TOML string"});
    return false;
  }
  if (s.flat.active && s.flat.is_key) {
    output = s.flat.quoted_key ? s.input.substr(s.flat.value_start,
                                                s.flat.stream_key_length + 2)
                               : s.input.substr(s.token.offset, s.token.length);
    return true;
  }
  const auto start = s.flat.active ? s.flat.value_start : [&]() -> std::size_t {
    return s.nodes[s.current].is_member ? s.member_data(s.current).source
                                        : s.nodes[s.current].payload;
  }();
  if (!s.flat.active && s.nodes[s.current].is_member && s.input[start] != '"' &&
      s.input[start] != '\'') {
    output = s.input.substr(s.token.offset, s.token.length);
    return true;
  }
  if (!s.flat.active) {
    // The index owns the canonical span; the published current token can
    // be modified by other pipeline stages. Extra terminal quotes in a
    // multiline value are included in its content span.
    const auto& token = s.nodes[s.current].token;
    const auto prefix = token.offset - start;
    const auto closing = prefix >= 3 ? 3U : 1U;
    output = s.input.substr(start, prefix + token.length + closing);
    return true;
  }
  string_codec::Cursor cursor{s.input, start};
  if (!string_codec::parse(cursor)) {
    detail::report_reader_error(*this, s, cursor.failure);
    return false;
  }
  output = s.input.substr(start, cursor.pos - start);
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_string(const state_type& s,
                                          std::string& output) const -> bool {
  output.clear();
  if (s.failure) return false;
  if ((!s.flat.active && s.current == absent) ||
      s.token.type != TokenType::Scalar ||
      s.token.context !=
          static_cast<std::uint8_t>(detail::NativeContext::string)) {
    detail::report_reader_error(
        *this, s,
        {ErrorCode::type_mismatch, s.token.offset, "expected TOML string"});
    return false;
  }
  if (s.flat.active && s.flat.is_key) {
    output.assign(s.input.substr(s.token.offset, s.token.length));
    return true;
  }
  if (!s.flat.active && s.nodes[s.current].is_member) {
    output = s.member_data(s.current).key;
    return true;
  }
  if (s.flat.single_pass && s.flat.verbatim_string) {
    output.assign(s.input.substr(s.token.offset, s.token.length));
    return true;
  }
  if (!s.flat.active && s.nodes[s.current].verbatim_string) {
    const auto& token = s.nodes[s.current].token;
    output.assign(s.input.substr(token.offset, token.length));
    return true;
  }
  const auto start =
      s.flat.active ? s.flat.value_start : s.nodes[s.current].payload;
  string_codec::Cursor cursor{s.input, start};
  if (!string_codec::try_basic_string(cursor, &output) &&
      !string_codec::parse(cursor, &output)) {
    output.clear();
    detail::report_reader_error(*this, s, cursor.failure);
    return false;
  }
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_semantic(const state_type& s,
                                            LocalDateValue& output) const
    -> bool {
  return read_temporal(s, output, detail::TemporalKind::date,
                       detail::parse_local_date);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_semantic(const state_type& s,
                                            LocalTimeValue& output) const
    -> bool {
  return read_temporal(s, output, detail::TemporalKind::time,
                       detail::parse_local_time);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_semantic(const state_type& s,
                                            LocalDateTimeValue& output) const
    -> bool {
  return read_temporal(s, output, detail::TemporalKind::local_datetime,
                       detail::parse_local_datetime);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_semantic(const state_type& s,
                                            OffsetDateTimeValue& output) const
    -> bool {
  return read_temporal(s, output, detail::TemporalKind::offset_datetime,
                       detail::parse_offset_datetime);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::read_semantic(const state_type& s,
                                            InstantValue& output) const -> bool {
  output = {};
  OffsetDateTimeValue offset;
  if (!read_semantic(s, offset)) return false;
  if (!detail::offset_to_instant(offset, output)) {
    detail::report_reader_error(*this, s,
                                {ErrorCode::conversion_error, s.token.offset,
                                 "TOML date-time cannot identify an Instant"});
    return false;
  }
  return true;
}

template <std::size_t MaxDepth>
template <class Scan, class Deferred, StringLiteral... Keys, class... Fns>
auto Reader<MaxDepth>::match_const_key(
    state_type& s, std::tuple<meta::Handler<Keys, Fns>...>& handlers, Scan&&,
    Deferred) const -> bool {
  using Metadata = meta::detail::KeyMetadata<Keys...>;
  if (s.flat.active) {
    if (!s.flat.is_key || s.token.type != TokenType::Scalar) return false;
    if (s.flat.stream_key_index < sizeof...(Keys) &&
        s.token.offset == s.flat.stream_key_offset &&
        s.token.length == s.flat.stream_key_length) {
      const auto schema = s.flat.phase == FlatPhase::root_value
                              ? s.stream_root_keys
                              : s.stream_row_keys;
      if (schema.size() == sizeof...(Keys) &&
          schema.data() == Metadata::keys.data()) {
        meta::detail::NoCommit commit;
        return meta::detail::invoke_index<Metadata>(
            s.flat.stream_key_index, handlers, commit,
            std::index_sequence_for<Fns...>{});
      }
    }
    return meta::match(s.input.substr(s.token.offset, s.token.length), handlers);
  }
  if (s.current == absent || s.token.type != TokenType::Scalar) return false;
  const auto key = s.nodes[s.current].is_member
                       ? std::string_view{s.member_data(s.current).key}
                       : std::string_view{};
  return meta::match(key, handlers);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::prepare_flat_inline_stream(
    state_type& s, input_type input, std::span<const std::string_view> root_keys,
    std::span<const std::string_view> row_keys, std::string_view collection_key,
    bool direct_store) const -> bool {
  if constexpr (MaxDepth < 4) return false;
  if (root_keys.size() > 64 || row_keys.size() > 64 || collection_key.empty())
    return false;
  if (!finish_flat_preflight(s, input)) return false;  // UTF-8, not syntax.
  s.flat.single_pass = true;
  s.flat.direct_store = direct_store;
  s.flat.first_header = absent;
  s.stream_root_keys = root_keys;
  s.stream_row_keys = row_keys;
  s.stream_collection_key = collection_key;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::prepare_ordinary_stream(
    state_type& s, input_type input, std::span<const std::string_view> root_keys,
    std::span<const std::string_view> row_keys,
    std::string_view collection_key) const -> bool {
  state_type prefix;
  prefix.input = input.substr(0, 384);
  for (unsigned i = 0; i < 4; ++i) {
    whitespace(prefix, true);
    if (at(prefix, '[') && !flat_header(prefix).empty()) return false;
    const auto key = flat_key(prefix);
    if (key.empty() || key == collection_key) break;
    whitespace(prefix, false);
    if (!at(prefix, '=')) break;
    ++prefix.pos;
    whitespace(prefix, false);
    if (!flat_scalar<false>(prefix) || !line_end(prefix)) break;
  }
  return prepare_flat_inline_stream(s, input, root_keys, row_keys,
                                    collection_key, false);
}

template <std::size_t MaxDepth>
template <class RootKeys, class RowKeys, bool AllowQuotedKeys>
auto Reader<MaxDepth>::prepare_ordinary_stream(
    state_type& s, input_type input, std::string_view collection_key) const
    -> bool {
  if (!prepare_ordinary_stream(s, input, RootKeys::keys, RowKeys::keys,
                               collection_key))
    return false;
  s.flat.allow_quoted_keys = AllowQuotedKeys;
  s.stream_find_root_key = stream_key_lookup<RootKeys>;
  s.stream_find_row_key = stream_key_lookup<RowKeys>;
  s.stream_collection_index = stream_key_lookup<RootKeys>(collection_key);
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::prepare_flat_document(state_type& s,
                                                    input_type in) const
    -> bool {
  if constexpr (MaxDepth < 3) return false;
  return prepare_aot_document(s, in) || prepare_inline_document(s, in);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::finish_flat_preflight(state_type& s, input_type in)
    -> bool {
  if (detail::invalid_utf8_offset(in) != in.size()) return false;
  s = {};
  s.input = in;
  s.flat.active = true;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::prepare_aot_document(state_type& s, input_type in)
    -> bool {
  state_type scan;
  scan.input = in;
  std::array<std::string_view, 16> keys{};
  std::size_t count = 0;
  std::string_view group{};
  std::size_t first_header = 0;
  for (;;) {
    whitespace(scan, true);
    if (scan.failure) return false;
    if (scan.pos == in.size()) break;
    if (at(scan, '[')) {
      const auto start = scan.pos;
      const auto name = flat_header(scan);
      if (name.empty()) return false;
      if (group.empty()) {
        for (std::size_t i = 0; i < count; ++i)
          if (keys[i] == name) return false;
        group = name;
        first_header = start;
      } else if (name != group) {
        return false;
      }
      count = 0;
      continue;
    }
    const auto key = flat_key(scan);
    if (key.empty() || count == keys.size()) return false;
    for (std::size_t i = 0; i < count; ++i)
      if (keys[i] == key) return false;
    keys[count++] = key;
    whitespace(scan, false);
    if (!at(scan, '=')) return false;
    ++scan.pos;
    whitespace(scan, false);
    if (at(scan, '[')) {
      if (!group.empty() && MaxDepth < 4) return false;
      ++scan.pos;
      whitespace(scan, true);
      while (!at(scan, ']')) {
        if (!flat_scalar<false>(scan)) return false;
        whitespace(scan, true);
        if (at(scan, ']')) break;
        if (!at(scan, ',')) return false;
        ++scan.pos;
        whitespace(scan, true);
      }
      ++scan.pos;
    } else if (!flat_scalar<false>(scan)) {
      return false;
    }
    if (!line_end(scan)) return false;
  }
  if (group.empty() || !finish_flat_preflight(s, in)) return false;
  s.flat.first_header = first_header;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::preflight_flat_array(state_type& scan) -> bool {
  while (!at(scan, ']')) {
    if (!flat_scalar<false>(scan)) return false;
    whitespace(scan, true);
    if (at(scan, ']')) break;
    if (!at(scan, ',')) return false;
    ++scan.pos;
    whitespace(scan, true);
  }
  ++scan.pos;
  return !scan.failure;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::preflight_inline_row(state_type& scan) -> bool {
  if (!at(scan, '{')) return false;
  ++scan.pos;
  whitespace(scan, false);
  std::array<std::string_view, 16> keys{};
  std::size_t count = 0;
  while (!at(scan, '}')) {
    if (!preflight_flat_key(scan, keys, count)) return false;
    if (at(scan, '[')) {
      if constexpr (MaxDepth < 4) return false;
      ++scan.pos;
      whitespace(scan, true);
      if (!preflight_flat_array(scan)) return false;
    } else if (!flat_scalar<false>(scan)) {
      return false;
    }
    whitespace(scan, false);
    if (at(scan, '}')) break;
    if (!at(scan, ',')) return false;
    ++scan.pos;
    whitespace(scan, false);
    if (at(scan, '}')) return false;
  }
  ++scan.pos;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::prepare_inline_document(state_type& s,
                                                      input_type in) -> bool {
  state_type scan;
  scan.input = in;
  std::array<std::string_view, 16> keys{};
  std::size_t count = 0;
  std::size_t group = absent;
  for (;;) {
    whitespace(scan, true);
    if (scan.failure) return false;
    if (scan.pos == in.size()) break;
    if (!preflight_flat_key(scan, keys, count)) return false;
    if (at(scan, '[')) {
      const auto start = scan.pos++;
      whitespace(scan, true);
      if (at(scan, '{')) {
        if (group != absent) return false;
        group = start;
        while (!at(scan, ']')) {
          if (!preflight_inline_row(scan)) return false;
          whitespace(scan, true);
          if (at(scan, ']')) break;
          if (!at(scan, ',')) return false;
          ++scan.pos;
          whitespace(scan, true);
        }
        ++scan.pos;
      } else if (!preflight_flat_array(scan)) {
        return false;
      }
    } else if (!flat_scalar<false>(scan)) {
      return false;
    }
    if (!line_end(scan)) return false;
  }
  if (group == absent || !finish_flat_preflight(s, in)) return false;
  s.flat.inline_group = group;
  s.flat.first_header = absent;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::stream_collection_pending(
    const state_type& s) const -> bool {
  return s.flat.direct_store && s.flat.next_is_group &&
         s.flat.phase == FlatPhase::root_value && !s.failure && at(s, '[');
}

template <std::size_t MaxDepth>
template <class Result>
auto Reader<MaxDepth>::try_read_flat_array(state_type& s, Result& out) const
    -> bool {
  if (s.failure || s.token.type != TokenType::ArrayBegin ||
      s.flat.phase != FlatPhase::array_first)
    return false;
  if (s.flat.single_pass && !s.flat.direct_store &&
      s.flat.after_array == FlatPhase::inline_member &&
      read_inline_numbers(s, out))
    return true;
  if constexpr (std::integral<typename Result::value_type>) {
    if (s.flat.direct_store) return read_flat_array_impl<true>(s, out);
    return read_flat_array_impl<false>(s, out);
  } else {
    return false;
  }
}

template <std::size_t MaxDepth>
HOSQ_COLD_NOINLINE inline auto Reader<MaxDepth>::local_array_integer_slow(
    std::string_view input, std::size_t start) -> ArrayInteger {
  state_type cursor;
  cursor.input = input;
  cursor.pos = start;
  if (!parse_leaf(cursor, start)) return {};
  const auto* value = std::get_if<std::int64_t>(&cursor.scalar);
  return value == nullptr ? ArrayInteger{} : ArrayInteger{cursor.pos, *value};
}

template <std::size_t MaxDepth>
HOSQ_COLD_NOINLINE inline auto Reader<MaxDepth>::local_array_whitespace_slow(
    std::string_view input, std::size_t start) -> std::size_t {
  state_type cursor;
  cursor.input = input;
  cursor.pos = start;
  whitespace(cursor, true);
  return cursor.failure ? absent : cursor.pos;
}

template <std::size_t MaxDepth>
template <class T>
HOSQ_ALWAYS_INLINE auto Reader<MaxDepth>::try_parse_local_typed_integer(
    const char* first, const char* end, std::string_view input, T& out,
    const char*& parsed_end) -> bool {
  auto p = first;
  const bool negative = *p == '-';
  if (negative || *p == '+') ++p;
  const auto* const digits = p;
  // An int64 accumulator safely covers ten decimal digits. The
  // destination range check still rejects overflow for 32-bit output.
  constexpr auto kLocalDigits = sizeof(T) == 4 ? 10 : 9;
  std::int64_t number = 0;
  while (p < end && static_cast<unsigned>(*p - '0') <= 9 &&
         p - digits < kLocalDigits) {
    number = number * 10 + *p++ - '0';
  }
  if (p != digits && (p - digits == 1 || *digits != '0') &&
      (p == end || scalar_delimiter(*p))) [[likely]] {
    if (negative) number = -number;
    if (!std::in_range<T>(number)) return false;
    out = static_cast<T>(number);
    parsed_end = p;
    return true;
  }
  const auto item = local_array_integer_slow(
      input, static_cast<std::size_t>(first - input.data()));
  if (item.end == absent || !std::in_range<T>(item.value)) return false;
  out = static_cast<T>(item.value);
  parsed_end = input.data() + item.end;
  return true;
}

template <std::size_t MaxDepth>
HOSQ_ALWAYS_INLINE auto Reader<MaxDepth>::skip_local_typed_array_space(
    const char*& p, const char* end, std::string_view input) -> bool {
  while (p < end) {
    const char ch = *p;
    if (ch == ' ' || ch == '\t' || ch == '\n') {
      ++p;
    } else if (ch == '#' || ch == '\r') [[unlikely]] {
      const auto pos = local_array_whitespace_slow(
          input, static_cast<std::size_t>(p - input.data()));
      if (pos == absent) return false;
      p = input.data() + pos;
      break;
    } else {
      break;
    }
  }
  return p < end;
}

template <std::size_t MaxDepth>
template <class Result>
HOSQ_ALWAYS_INLINE auto Reader<MaxDepth>::read_inline_numbers(state_type& state,
                                                              Result& out)
    -> bool {
  using T = typename Result::value_type;
  const auto input = state.input;
  const char* p = input.data() + state.pos;
  const char* const end = input.data() + input.size();
  if (!skip_local_typed_array_space(p, end, input)) return false;
  Result parsed;
  std::array<T, 64> block{};
  std::size_t count = 0;
  const auto flush = [&]() -> void {
    parsed.insert(parsed.end(), block.data(), block.data() + count);
    count = 0;
  };
  double number{};
  while (*p != ']') {
    T val{};
    const char* parsed_end = nullptr;
    if constexpr (std::floating_point<T>) {
      if (!plain_real(p, end, number, parsed_end) ||
          !decode::detail::lossless_float(number, val))
        return false;
    } else {
      if (!try_parse_local_typed_integer(p, end, input, val, parsed_end))
        return false;
    }
    block[count++] = val;
    if (count == block.size()) flush();
    p = parsed_end;
    if (!skip_local_typed_array_space(p, end, input)) return false;
    if (*p == ']') break;
    if (*p != ',') return false;
    if (!skip_local_typed_array_space(++p, end, input)) return false;
  }
  if (count != 0) flush();
  const auto pos = static_cast<std::size_t>(p - input.data());
  state.pos = pos + 1;
  state.scalar = {};
  state.token = {pos, 0, TokenType::ArrayEnd, 0};
  state.flat.phase = FlatPhase::inline_member;
  out = std::move(parsed);
  return true;
}

template <std::size_t MaxDepth>
template <bool Stream, class Result>
auto Reader<MaxDepth>::read_flat_array_impl(state_type& s, Result& out) const
    -> bool {
  using T = typename Result::value_type;
  const auto before = s.checkpoint();
  const auto decline = [&]() -> bool {
    s.rollback(before);
    return false;
  };
  Result parsed;
  std::array<T, 64> block{};
  std::size_t count = 0;
  const auto flush = [&]() -> void {
    parsed.insert(parsed.end(), block.data(), block.data() + count);
    count = 0;
  };
  whitespace(s, true);
  while (!at(s, ']')) {
    if (s.failure || s.pos == s.input.size()) return decline();
    std::int64_t value = 0;
    const bool decimal = Stream ? stream_decimal(s.input, s.pos, value)
                                : flat_decimal<true>(s.input, s.pos, value);
    if (!decimal) {
      if (!flat_scalar(s)) return decline();
      const auto* integer = std::get_if<std::int64_t>(&s.scalar);
      if (integer == nullptr) return decline();
      value = *integer;
    }
    if (!std::in_range<T>(value)) return decline();
    block[count++] = static_cast<T>(value);
    if (count == block.size()) flush();
    whitespace(s, true);
    if (at(s, ']')) break;
    if (!at(s, ',')) return decline();
    ++s.pos;
    whitespace(s, true);
  }
  const auto close = s.pos++;
  if (s.flat.after_array != FlatPhase::inline_member && !line_end(s))
    return decline();
  if (count != 0) flush();
  s.scalar = {};
  s.token = {close, 0, TokenType::ArrayEnd, 0};
  s.flat.phase = s.flat.after_array;
  out = std::move(parsed);
  return true;
}

template <std::size_t MaxDepth>
template <StringLiteral Key>
auto Reader<MaxDepth>::inline_key(state_type& s, InlineKey& out) -> bool {
  constexpr auto plain = []() -> auto {
    if (Key.view().empty()) return false;
    for (unsigned char c : Key.view())
      if (!bare_stream_key_char(c)) return false;
    return true;
  }();
  if constexpr (!plain) return false;
  if (!s.flat.single_pass || s.failure || !s.stream_find_row_key ||
      (s.flat.phase != FlatPhase::inline_member &&
       s.flat.phase != FlatPhase::inline_key))
    return false;
  const auto input = s.input;
  auto pos = advance_horizontal(input, s.pos);
  if (s.flat.phase == FlatPhase::inline_member) {
    if (pos == input.size() || input[pos] != ',') return false;
    ++pos;
    pos = advance_horizontal(input, pos);
  }
  constexpr auto key = Key.view();
  const char kq = pos < input.size() ? input[pos] : 0;
  const bool quoted = kq == '"' || kq == '\'';
  if (quoted && !s.flat.allow_quoted_keys) return false;
  if (quoted) ++pos;
  const auto start = pos;
  if (!input.substr(pos).starts_with(key)) return false;
  pos += key.size();
  if (quoted) {
    if (pos == input.size() || input[pos] != kq) return false;
    ++pos;
  }
  pos = advance_horizontal(input, pos);
  if (pos == input.size() || input[pos] != '=') return false;
  ++pos;
  pos = advance_horizontal(input, pos);
  const auto index = s.stream_find_row_key(key);
  if (pos == input.size() || index >= 64 ||
      (s.flat.seen_row & (std::uint64_t{1} << index)))
    return false;
  out = {start, pos, index};
  return true;
}

template <std::size_t MaxDepth>
template <StringLiteral Key>
auto Reader<MaxDepth>::try_read_const_member(state_type& s) const -> bool {
  InlineKey key{};
  if (!inline_key<Key>(s, key)) return false;
  s.flat.seen_row |= std::uint64_t{1} << key.index;
  s.flat.phase = FlatPhase::inline_value;
  s.pos = key.value;
  s.token = {key.start, Key.view().size(), TokenType::Scalar,
             static_cast<std::uint8_t>(detail::NativeContext::string)};
  (void)next_token_impl(s);
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::try_end_inline_object(state_type& s) const
    -> bool {
  if (s.failure || !s.flat.single_pass ||
      s.flat.phase != FlatPhase::inline_member)
    return false;
  const auto pos = advance_horizontal(s.input, s.pos);
  return pos < s.input.size() && s.input[pos] == '}' && next_token_impl(s);
}

template <std::size_t MaxDepth>
template <StringLiteral Key, class Store>
auto Reader<MaxDepth>::try_read_inline_string(state_type& s, Store&& store) const
    -> bool {
  InlineKey key{};
  if (!inline_key<Key>(s, key)) return false;
  return try_read_inline_string_value(
      s, key.value, [&](std::string&& decoded) -> auto {
        s.flat.seen_row |= std::uint64_t{1} << key.index;
        std::forward<Store>(store)(std::move(decoded));
      });
}

template <std::size_t MaxDepth>
template <class Store>
auto Reader<MaxDepth>::try_read_matched_inline_string(state_type& s,
                                                      Store&& store) const
    -> bool {
  // Key dispatch has already consumed and checked the member name.
  if (s.failure || !s.flat.single_pass || !s.flat.is_key ||
      s.flat.phase != FlatPhase::inline_value || s.pos >= s.input.size())
    return false;
  return try_read_inline_string_value(s, s.pos, std::forward<Store>(store));
}

template <std::size_t MaxDepth>
template <class Store>
auto Reader<MaxDepth>::try_read_inline_string_value(state_type& s,
                                                    std::size_t start,
                                                    Store&& store) -> bool {
  const auto input = s.input;
  if (input[start] != '"' && input[start] != '\'') return false;
  string_codec::Cursor cursor{input, start};
  std::string decoded;
  if (!string_codec::try_basic_string(cursor, decoded) &&
      !string_codec::parse(cursor, &decoded))
    return false;
  s.flat.value_start = start;
  s.flat.is_key = false;
  s.flat.quoted_key = false;
  s.flat.verbatim_string = cursor.verbatim;
  s.flat.stream_key_index = 64;
  s.flat.phase = FlatPhase::inline_member;
  s.scalar = {};
  s.pos = cursor.pos;
  s.token = cursor.token;
  s.token.context = static_cast<std::uint8_t>(detail::NativeContext::string);
  std::forward<Store>(store)(std::move(decoded));
  return true;
}

template <std::size_t MaxDepth>
template <class Store>
auto Reader<MaxDepth>::try_read_flat_plain_string(state_type& s,
                                                  Store&& store) const -> bool {
  const bool root = s.flat.phase == FlatPhase::root_value;
  const bool member = s.flat.phase == FlatPhase::inline_value;
  if (!s.flat.active || s.flat.single_pass ||
      (!root && !member && s.flat.phase != FlatPhase::row_value) ||
      s.pos == s.input.size())
    return false;
  const auto first = s.pos;
  const char quote = s.input[first];
  if (quote != '"' && quote != '\'') return false;
  if (s.input.size() - first >= 3 && s.input[first + 1] == quote &&
      s.input[first + 2] == quote)
    return false;
  const auto last = s.input.find(quote, first + 1);
  if (last == std::string_view::npos) return false;
  const auto plain = s.input.substr(first + 1, last - first - 1);
  if (quote == '"' && plain.find('\\') != std::string_view::npos) return false;

  // The preflight has already checked lexical string and UTF-8 validity.
  s.pos = last + 1;
  s.flat.phase = member ? FlatPhase::inline_member
                 : root ? FlatPhase::root_key
                        : FlatPhase::row_key;
  s.flat.value_start = first;
  s.flat.is_key = false;
  s.scalar = {};
  s.token = {first + 1, plain.size(), TokenType::Scalar,
             static_cast<std::uint8_t>(detail::NativeContext::string)};
  const bool complete = member || line_end(s);
  if (complete) std::forward<Store>(store)(plain);
  return true;
}

template <std::size_t MaxDepth>
constexpr auto Reader<MaxDepth>::bare_stream_key_char(unsigned char c) -> bool {
  return ((c | 0x20U) - 'a' <= 'z' - 'a') || (c - 0U - '0' <= 9) || c == '_' ||
         c == '-';
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::flat_key(state_type& s) -> std::string_view {
  whitespace(s, false);
  const auto start = s.pos;
  while (s.pos < s.input.size()) {
    if (!bare_stream_key_char(static_cast<unsigned char>(s.input[s.pos]))) break;
    ++s.pos;
  }
  s.token = {start, s.pos - start, TokenType::Scalar,
             static_cast<std::uint8_t>(detail::NativeContext::string)};
  return s.input.substr(start, s.pos - start);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::flat_header(state_type& s) -> std::string_view {
  if (!at(s, '[')) return {};
  ++s.pos;
  if (!at(s, '[')) return {};
  ++s.pos;
  const auto key = flat_key(s);
  whitespace(s, false);
  if (key.empty() || !at(s, ']')) return {};
  ++s.pos;
  if (!at(s, ']')) return {};
  ++s.pos;
  if (!line_end(s)) return {};
  return key;
}

template <std::size_t MaxDepth>
template <bool Decode>
auto Reader<MaxDepth>::flat_decimal(std::string_view in, std::size_t& position,
                                    std::int64_t& out) -> bool {
  auto p = position;
  const bool negative{in[p] == '-'};
  if (negative || in[p] == '+') ++p;
  if (p == in.size()) return false;
  const auto start = p;
  if (in[p] < '0' || in[p] > '9') return false;
  std::int64_t value = 0;
  while (p < in.size() && in[p] >= '0' && in[p] <= '9') {
    if (p - start == 9) return false;
    if constexpr (Decode) value = value * 10 + in[p] - '0';
    ++p;
  }
  if ((p < in.size() && !scalar_delimiter(in[p])) ||
      (in[start] == '0' && p - start > 1))
    return false;
  position = p;
  if constexpr (Decode) out = negative ? -value : value;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::stream_decimal(std::string_view in,
                                             std::size_t& pos,
                                             std::int64_t& decoded) -> bool {
  auto p = pos;
  const bool negative = in[p] == '-';
  if (negative || in[p] == '+') ++p;
  const auto start = p;
  std::uint64_t number = 0;
  while (p < in.size() && p - start < 19 &&
         static_cast<unsigned>(in[p] - '0') <= 9) {
    number = number * 10 + static_cast<unsigned>(in[p] - '0');
    ++p;
  }
  if (p == start || (p - start > 1 && in[start] == '0') ||
      (p < in.size() && !scalar_delimiter(in[p])))
    return false;
  constexpr auto positive_limit =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  if (number > positive_limit + negative) return false;
  decoded =
      static_cast<std::int64_t>(negative ? std::uint64_t{} - number : number);
  pos = p;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::plain_real(const char* first, const char* end,
                                         double& number, const char*& next)
    -> bool {
#if HOSQ_USE_FAST_FLOAT
  const char* digits = first;
  if (*digits == '+' || *digits == '-') ++digits;
  const char* mark = digits;
  while (mark != end && static_cast<unsigned>(*mark - '0') <= 9) ++mark;
  if (mark == digits || mark == end ||
      (*mark != '.' && *mark != 'e' && *mark != 'E'))
    return false;
  if (*first == '+') ++first;
  const auto result =
      fast_float::from_chars(first, end, number, fast_float::chars_format::json);
  if (result.ec == std::errc{} &&
      (result.ptr == end || scalar_delimiter(*result.ptr))) {
    next = result.ptr;
    return true;
  }
#else
  (void)first;
  (void)end;
  (void)number;
  (void)next;
#endif
  return false;
}

template <std::size_t MaxDepth>
template <bool Decode>
auto Reader<MaxDepth>::flat_scalar(state_type& s) -> bool {
  if (s.failure || s.pos == s.input.size() || at(s, '[') || at(s, '{'))
    return false;
  s.scalar = {};
  const auto start = s.pos;
  s.flat.value_start = start;
  std::int64_t value = 0;
  const bool decimal = Decode && s.flat.direct_store
                           ? stream_decimal(s.input, s.pos, value)
                           : flat_decimal<Decode>(s.input, s.pos, value);
  if (decimal) {
    if constexpr (Decode) {
      s.scalar = value;
      scalar_token(s, start, detail::NativeContext::number);
    }
    return true;
  }
  if constexpr (Decode) {
    const auto* const data = s.input.data();
    const char* next{};
    double number{};
    if (plain_real(data + start, data + s.input.size(), number, next)) {
      s.pos = static_cast<std::size_t>(next - data);
      s.scalar = number;
      scalar_token(s, start, detail::NativeContext::number);
      return true;
    }
  }
  return parse_leaf(s, start,
                    s.flat.single_pass ? &s.flat.verbatim_string : nullptr);
}

template <std::size_t MaxDepth>
HOSQ_COLD_NOINLINE inline auto Reader<MaxDepth>::resume_indexed_after(
    state_type& s, Token last) const -> bool {
  state_type indexed;
  reset(indexed, s.input);
  if (indexed.failure) {
    s.failure = indexed.failure;
    return false;
  }
  // The root always is the first indexed event. An implicit parent table
  // can share its synthetic byte offset, so it is not a coordinate search.
  const bool before_root_fields =
      last.type == TokenType::ObjectBegin && last.offset == 0;
  std::size_t boundary = before_root_fields ? 1 : absent;
  while (!before_root_fields && next_token_impl(indexed)) {
    const auto token = indexed.token;
    if (token.type == TokenType::End) break;
    if (token.offset != last.offset || token.length != last.length ||
        token.type != last.type || token.context != last.context)
      continue;
    if (boundary != absent)
      return fail(s, ErrorCode::unsupported_feature,
                  "ambiguous flat inline continuation boundary");
    boundary = indexed.cursor;
  }
  if (boundary == absent)
    return fail(s, ErrorCode::unsupported_feature,
                "flat inline continuation boundary not found");
  indexed.cursor = boundary;
  // A previously taken flat checkpoint may be restored after continuation.
  // The compact grammar metadata belongs to the borrowed input, not to the
  // current traversal representation.
  indexed.stream_root_keys = s.stream_root_keys;
  indexed.stream_row_keys = s.stream_row_keys;
  indexed.stream_collection_key = s.stream_collection_key;
  indexed.stream_find_root_key = s.stream_find_root_key;
  indexed.stream_find_row_key = s.stream_find_row_key;
  indexed.stream_collection_index = s.stream_collection_index;
  s = std::move(indexed);
  return next_token_impl(s);
}

template <std::size_t MaxDepth>
template <class Metadata>
auto Reader<MaxDepth>::stream_key_lookup(std::string_view key) noexcept
    -> std::size_t {
  return meta::detail::find_index<-1, Metadata, 0, Metadata::keys.size()>(key);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::track_stream_key(state_type& s,
                                               std::string_view key, bool root)
    -> bool {
  const auto lookup = root ? s.stream_find_root_key : s.stream_find_row_key;
  std::size_t index{};
  if (lookup != nullptr) {
    index = lookup(key);
  } else {
    // Key lists may be supplied at runtime.
    const auto keys = root ? s.stream_root_keys : s.stream_row_keys;
    const auto found = std::ranges::find(keys, key);
    index = found == keys.end() ? absent : found - keys.begin();
  }
  if (index == absent)
    return fail(s, ErrorCode::unknown_member, "unknown TOML stream key");
  auto& seen = root ? s.flat.seen_root : s.flat.seen_row;
  const auto bit = std::uint64_t{1} << index;
  if ((seen & bit) != 0)
    return fail(s, ErrorCode::duplicate_member, "duplicate TOML key");
  seen |= bit;
  if (lookup != nullptr) {
    s.flat.stream_key_index = static_cast<std::uint8_t>(index);
    s.flat.stream_key_offset = s.token.offset;
    s.flat.stream_key_length = s.token.length;
  }
  if (root)
    s.flat.next_is_group = lookup != nullptr ? index == s.stream_collection_index
                                             : key == s.stream_collection_key;
  return true;
}

template <std::size_t MaxDepth>
HOSQ_ALWAYS_INLINE auto Reader<MaxDepth>::advance_horizontal(std::string_view in,
                                                             std::size_t pos)
    -> std::size_t {
  while (pos < in.size() && (in[pos] == ' ' || in[pos] == '\t')) ++pos;
  return pos;
}

template <std::size_t MaxDepth>
HOSQ_ALWAYS_INLINE auto Reader<MaxDepth>::flat_stream_assignment(state_type& s,
                                                                 std::size_t pos,
                                                                 bool root)
    -> bool {
  const auto in = s.input;
  auto start = advance_horizontal(in, pos);
  const auto quote = s.flat.allow_quoted_keys && start < in.size() &&
                             (in[start] == '"' || in[start] == '\'')
                         ? in[start++]
                         : '\0';
  auto end = start;
  while (end < in.size() &&
         bare_stream_key_char(static_cast<unsigned char>(in[end])))
    ++end;
  if (end == start || (quote && (end == in.size() || in[end] != quote)))
    return false;
  pos = advance_horizontal(in, end + (quote != 0));
  if (pos == in.size() || in[pos] != '=') return false;
  s.pos = advance_horizontal(in, pos + 1);
  s.flat.quoted_key = quote != 0;
  s.flat.value_start = start - (quote != 0);
  s.flat.stream_key_length = end - start;
  s.token = {start, end - start, TokenType::Scalar,
             static_cast<std::uint8_t>(detail::NativeContext::string)};
  return track_stream_key(s, in.substr(start, end - start), root);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::flat_next(state_type& s) -> bool {
  const auto emit = [&](std::size_t offset, TokenType type,
                        FlatPhase next) -> bool {
    s.token = {offset, 0, type, 0};
    s.flat.phase = next;
    return true;
  };
  s.scalar = {};
  s.flat.is_key = false;
  s.flat.quoted_key = false;
  s.flat.verbatim_string = false;
  s.flat.stream_key_index = 64;
  switch (s.flat.phase) {
    case FlatPhase::root_begin:
      return emit(0, TokenType::ObjectBegin, FlatPhase::root_key);
    case FlatPhase::root_key:
    case FlatPhase::row_key: {
      const bool root = s.flat.phase == FlatPhase::root_key;
      whitespace(s, true);
      if (root && (s.flat.single_pass || s.flat.inline_group != absent) &&
          s.pos == s.input.size())
        return emit(s.pos, TokenType::ObjectEnd, FlatPhase::done);
      if (root && s.pos == s.flat.first_header) {
        const auto before = s.pos;
        if (flat_header(s).empty()) return false;
        s.pos = before;
        s.flat.phase = FlatPhase::group_value;
      } else if (!root && (at(s, '[') || s.pos == s.input.size())) {
        return emit(s.input.size(), TokenType::ObjectEnd, FlatPhase::row_begin);
      } else {
        if (s.flat.single_pass) {
          if (!flat_stream_assignment(s, s.pos, root)) return false;
        } else {
          const auto key = flat_key(s);
          if (key.empty()) return false;
          whitespace(s, false);
          if (!at(s, '=')) return false;
          ++s.pos;
          whitespace(s, false);
        }
        s.flat.phase = root ? FlatPhase::root_value : FlatPhase::row_value;
      }
      s.flat.is_key = true;
      return true;
    }
    case FlatPhase::root_value:
    case FlatPhase::row_value: {
      const auto next = s.flat.phase == FlatPhase::root_value
                            ? FlatPhase::root_key
                            : FlatPhase::row_key;
      if (at(s, '[')) {
        if (s.pos == s.flat.inline_group ||
            (s.flat.single_pass && s.flat.next_is_group))
          return emit(s.pos++, TokenType::ArrayBegin, FlatPhase::inline_first);
        s.flat.after_array = next;
        return emit(s.pos++, TokenType::ArrayBegin, FlatPhase::array_first);
      }
      s.flat.phase = next;
      return flat_scalar(s) && line_end(s);
    }
    case FlatPhase::group_value:
      return emit(s.pos, TokenType::ArrayBegin, FlatPhase::row_begin);
    case FlatPhase::row_begin: {
      whitespace(s, true);
      if (s.pos == s.input.size())
        return emit(s.pos, TokenType::ArrayEnd, FlatPhase::root_end);
      const auto start = s.pos;
      if (flat_header(s).empty()) return false;
      return emit(start, TokenType::ObjectBegin, FlatPhase::row_key);
    }
    case FlatPhase::inline_first:
    case FlatPhase::inline_tail: {
      whitespace(s, true);
      if (s.flat.phase == FlatPhase::inline_tail && !at(s, ']')) {
        if (!at(s, ',')) return false;
        ++s.pos;
        whitespace(s, true);
      }
      if (at(s, ']')) {
        const auto close = s.pos++;
        return line_end(s) &&
               emit(close, TokenType::ArrayEnd, FlatPhase::root_key);
      }
      if (!at(s, '{')) return false;
      s.flat.seen_row = 0;
      return emit(s.pos++, TokenType::ObjectBegin, FlatPhase::inline_key);
    }
    case FlatPhase::inline_key:
    case FlatPhase::inline_member: {
      if (s.flat.single_pass) {
        const auto in = s.input;
        auto pos = advance_horizontal(in, s.pos);
        if (pos == in.size()) return false;
        if (in[pos] == '}') {
          s.pos = pos + 1;
          return emit(pos, TokenType::ObjectEnd, FlatPhase::inline_tail);
        }
        if (s.flat.phase == FlatPhase::inline_member) {
          if (in[pos] != ',') return false;
          ++pos;
        }
        if (!flat_stream_assignment(s, pos, false)) return false;
        s.flat.phase = FlatPhase::inline_value;
        s.flat.is_key = true;
        return true;
      }
      whitespace(s, false);
      if (at(s, '}'))
        return emit(s.pos++, TokenType::ObjectEnd, FlatPhase::inline_tail);
      if (s.flat.phase == FlatPhase::inline_member) {
        if (!at(s, ',')) return false;
        ++s.pos;
      }
      const auto key = flat_key(s);
      if (key.empty()) return false;
      whitespace(s, false);
      if (!at(s, '=')) return false;
      ++s.pos;
      whitespace(s, false);
      s.flat.phase = FlatPhase::inline_value;
      s.flat.is_key = true;
      return true;
    }
    case FlatPhase::inline_value:
      if (at(s, '[')) {
        s.flat.after_array = FlatPhase::inline_member;
        return emit(s.pos++, TokenType::ArrayBegin, FlatPhase::array_first);
      }
      s.flat.phase = FlatPhase::inline_member;
      return flat_scalar(s);
    case FlatPhase::array_first:
    case FlatPhase::array_tail:
      whitespace(s, true);
      if (s.flat.phase == FlatPhase::array_tail && !at(s, ']')) {
        if (!at(s, ',')) return false;
        ++s.pos;
        whitespace(s, true);
      }
      if (at(s, ']')) {
        const auto close = s.pos++;
        return (s.flat.after_array == FlatPhase::inline_member || line_end(s)) &&
               emit(close, TokenType::ArrayEnd, s.flat.after_array);
      }
      s.flat.phase = FlatPhase::array_tail;
      return flat_scalar(s);
    case FlatPhase::root_end:
      return emit(s.input.size(), TokenType::ObjectEnd, FlatPhase::done);
    case FlatPhase::done:
      return emit(s.input.size(), TokenType::End, FlatPhase::done);
  }
  return false;
}

template <std::size_t MaxDepth>
template <class Value, class Parse>
auto Reader<MaxDepth>::read_temporal(const state_type& s, Value& output,
                                     detail::TemporalKind kind,
                                     Parse parse) const -> bool {
  output = {};
  if (s.failure) return false;
  if ((!s.flat.active && s.current == absent) ||
      s.token.type != TokenType::Scalar ||
      s.token.context !=
          static_cast<std::uint8_t>(detail::NativeContext::datetime)) {
    detail::report_reader_error(*this, s,
                                {ErrorCode::type_mismatch, s.token.offset,
                                 "expected native TOML date/time"});
    return false;
  }
  if ((!s.flat.active && s.current >= s.nodes.size()) ||
      s.token.offset > s.input.size() ||
      s.token.length > s.input.size() - s.token.offset) {
    detail::report_reader_error(*this, s,
                                {ErrorCode::invalid_state, s.token.offset,
                                 "invalid TOML date/time token span"});
    return false;
  }
  const auto text = s.input.substr(s.token.offset, s.token.length);
  if (detail::classify_temporal(text) != kind) {
    detail::report_reader_error(
        *this, s,
        {ErrorCode::type_mismatch, s.token.offset,
         "TOML date/time category does not match schema"});
    return false;
  }
  Value parsed;
  if (!parse(text, parsed)) {
    detail::report_reader_error(
        *this, s,
        {ErrorCode::conversion_error, s.token.offset,
         "TOML date/time is not representable without loss"});
    return false;
  }
  output = parsed;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::at(const state_type& s, char c) -> bool {
  return s.pos < s.input.size() && s.input[s.pos] == c;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::make_container(state_type& s, TokenType type,
                                             std::size_t offset) -> std::size_t {
  Node node;
  node.token = {offset, 0, type, 0};
  node.payload = s.containers.size();
  s.containers.emplace_back().end = s.input.size();
  s.nodes.push_back(node);
  return s.nodes.size() - 1;
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::append_child(state_type& s, std::size_t parent,
                                           std::size_t child) {
  auto& p = s.container(parent);
  if (p.last_child == absent)
    p.first_child = child;
  else
    s.nodes[p.last_child].next_sibling = child;
  p.last_child = child;
  ++p.child_count;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::hash_key(std::string_view name) noexcept
    -> std::size_t {
  std::uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : name) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return static_cast<std::size_t>(h);
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::index_insert(const state_type& s,
                                           std::vector<std::size_t>& idx,
                                           std::size_t id) noexcept {
  const std::size_t mask = idx.size() - 1;
  std::size_t slot = hash_key(s.member_data(id).key) & mask;
  while (idx[slot] != absent) slot = (slot + 1) & mask;
  idx[slot] = id;
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::rebuild_index(state_type& s, std::size_t object,
                                            std::size_t buckets) {
  auto& table = s.container(object);
  if (table.child_index == absent) {
    table.child_index = s.child_indices.size();
    s.child_indices.emplace_back();
  }
  auto& idx = s.child_indices[table.child_index];
  idx.assign(buckets, absent);
  for (auto id = table.first_child; id != absent; id = s.nodes[id].next_sibling)
    index_insert(s, idx, id);
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::member(const state_type& s, std::size_t object,
                                     std::string_view name) -> std::size_t {
  const auto& node = s.container(object);
  if (node.child_index != absent) {
    const auto& idx = s.child_indices[node.child_index];
    const std::size_t mask = idx.size() - 1;
    std::size_t slot = hash_key(name) & mask;
    while (true) {
      const auto key = idx[slot];
      if (key == absent) return absent;
      if (s.member_data(key).key == name) return key;
      slot = (slot + 1) & mask;
    }
  }
  for (auto key = node.first_child; key != absent;
       key = s.nodes[key].next_sibling)
    if (s.member_data(key).key == name) return key;
  return absent;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::attach(state_type& s, std::size_t object,
                                     const KeyPart& key, std::size_t value)
    -> std::size_t {
  Node node;
  node.token = key.token;
  node.payload = s.members.size();
  node.is_member = true;
  s.members.push_back({key.name, key.source, value});
  const auto id = s.nodes.size();
  s.nodes.push_back(node);
  append_child(s, object, id);
  const auto& obj = s.container(object);
  if (obj.child_index != absent) {
    auto& idx = s.child_indices[obj.child_index];
    if (obj.child_count * 2 > idx.size()) {
      rebuild_index(s, object, idx.size() * 2);
    } else {
      index_insert(s, idx, id);
    }
  } else if (obj.child_count >= kIndexThreshold) {
    rebuild_index(s, object, kIndexThreshold * 2);
  }
  return id;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::table_child(state_type& s, std::size_t parent,
                                          const KeyPart& key, bool dotted)
    -> std::size_t {
  if (s.container(parent).sealed) {
    fail(s, ErrorCode::duplicate_member, "cannot extend inline TOML table");
    return absent;
  }
  const auto k = member(s, parent, key.name);
  if (k == absent) {
    const auto child =
        make_container(s, TokenType::ObjectBegin, key.token.offset);
    s.container(child).defined = dotted;
    attach(s, parent, key, child);
    return child;
  }
  auto child = s.member_data(k).value;
  if (!dotted && s.nodes[child].token.type == TokenType::ArrayBegin &&
      s.container(child).array_of_tables)
    child = s.container(child).last_child;
  if (s.nodes[child].token.type != TokenType::ObjectBegin ||
      s.container(child).sealed) {
    fail(s, ErrorCode::duplicate_member,
         "TOML table conflicts with existing value");
    return absent;
  }
  if (dotted && s.container(child).explicit_header) {
    fail(s, ErrorCode::duplicate_member,
         "dotted key cannot extend explicitly declared TOML table");
    return absent;
  }
  if (dotted) s.container(child).defined = true;
  return child;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::declare_table(state_type& s, const KeyPath& path,
                                            bool array, std::size_t start)
    -> std::size_t {
  std::size_t parent = 0;
  for (std::size_t i = 0; i + 1 < path.size(); ++i) {
    parent = table_child(s, parent, path[i], false);
    if (parent == absent) return absent;
  }
  if (s.container(parent).sealed) {
    fail(s, ErrorCode::duplicate_member, "cannot extend inline TOML table");
    return absent;
  }
  const auto& last = path.back();
  const auto key = member(s, parent, last.name);
  std::size_t value{};
  if (key == absent) {
    value = make_container(
        s, array ? TokenType::ArrayBegin : TokenType::ObjectBegin, start);
    attach(s, parent, last, value);
    s.container(value).array_of_tables = array;
  } else {
    value = s.member_data(key).value;
    if (array) {
      if (s.nodes[value].token.type != TokenType::ArrayBegin ||
          !s.container(value).array_of_tables) {
        fail(s, ErrorCode::duplicate_member,
             "array table conflicts with TOML value");
        return absent;
      }
    } else if (s.nodes[value].token.type != TokenType::ObjectBegin ||
               s.container(value).defined || s.container(value).sealed) {
      fail(s, ErrorCode::duplicate_member, "duplicate TOML table");
      return absent;
    }
  }
  if (array) {
    const auto child = make_container(s, TokenType::ObjectBegin, start);
    s.container(child).defined = true;
    s.container(child).explicit_header = true;
    append_child(s, value, child);
    return child;
  }
  s.container(value).defined = true;
  s.container(value).explicit_header = true;
  return value;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::assignment(state_type& s, std::size_t object,
                                         std::size_t depth) -> bool {
  KeyPath path;
  if (!key_path(s, path)) return false;
  if (!at(s, '='))
    return fail(s, ErrorCode::unexpected_token, "expected TOML equals");
  ++s.pos;
  whitespace(s, false);
  const auto value = parse_value(s, depth + 1);
  if (value == absent) return false;
  for (std::size_t i = 0; i + 1 < path.size(); ++i) {
    object = table_child(s, object, path[i], true);
    if (object == absent) return false;
  }
  if (s.container(object).sealed ||
      member(s, object, path.back().name) != absent)
    return fail(s, ErrorCode::duplicate_member, "duplicate TOML key");
  attach(s, object, path.back(), value);
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::index_events(state_type& s, std::size_t node,
                                           std::size_t depth) -> bool {
  const auto type = s.nodes[node].token.type;
  const bool object = type == TokenType::ObjectBegin;
  const bool container = object || type == TokenType::ArrayBegin;
  if (container && depth > MaxDepth)
    return fail(s, ErrorCode::depth_limit_exceeded, "TOML container depth");
  s.events.push_back({node, type});
  if (!container) return true;
  for (auto child = s.container(node).first_child; child != absent;
       child = s.nodes[child].next_sibling) {
    if (object) {
      s.events.push_back({child, TokenType::Scalar});
      if (!index_events(s, s.member_data(child).value, depth + 1)) return false;
    } else if (!index_events(s, child, depth + 1))
      return false;
  }
  s.events.push_back(
      {node, object ? TokenType::ObjectEnd : TokenType::ArrayEnd});
  return true;
}

template <std::size_t MaxDepth>
inline void Reader<MaxDepth>::whitespace(state_type& s, bool lines) {
  while (s.pos < s.input.size()) {
    const char c = s.input[s.pos];
    if (c == ' ' || c == '\t' || (lines && c == '\n'))
      ++s.pos;
    else if (lines && c == '\r') {
      ++s.pos;
      if (!at(s, '\n')) {
        fail(s, ErrorCode::invalid_token, "bare TOML carriage return");
        return;
      }
      ++s.pos;
    } else if (lines && c == '#') {
      if (!comment(s)) return;
    } else
      break;
  }
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::comment(state_type& s) -> bool {
  while (s.pos < s.input.size() && !at(s, '\n') && !at(s, '\r')) {
    const auto b = static_cast<unsigned char>(s.input[s.pos++]);
    if ((b < 0x20 && b != '\t') || b == 0x7f)
      return fail(s, ErrorCode::invalid_token, "control byte in TOML comment");
  }
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::line_end(state_type& s) -> bool {
  whitespace(s, false);
  if (at(s, '#') && !comment(s)) return false;
  if (s.pos == s.input.size()) return true;
  if (at(s, '\r')) {
    ++s.pos;
    if (!at(s, '\n'))
      return fail(s, ErrorCode::invalid_token, "bare TOML carriage return");
  }
  if (!at(s, '\n'))
    return fail(s, ErrorCode::unexpected_token, "expected TOML line end");
  ++s.pos;
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::string(state_type& s, std::string* decoded,
                                     bool is_key, bool* verbatim) -> bool {
  string_codec::Cursor cursor{s.input, s.pos};
  const bool valid = string_codec::try_basic_string(cursor, decoded) ||
                     string_codec::parse(cursor, decoded, is_key);
  s.pos = cursor.pos;
  if (!valid) return fail(s, cursor.failure.code, cursor.failure.detail);
  if (verbatim != nullptr) *verbatim = cursor.verbatim;
  s.token = cursor.token;
  s.token.context = static_cast<std::uint8_t>(detail::NativeContext::string);
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::key_path(state_type& s, KeyPath& parts) -> bool {
  for (;;) {
    whitespace(s, false);
    if (s.failure) return false;
    KeyPart part;
    part.source = s.pos;
    if (at(s, '"') || at(s, '\'')) {
      if (!string(s, &part.name, true)) return false;
      part.token = s.token;
    } else {
      const auto start = s.pos;
      while (s.pos < s.input.size()) {
        const char c = s.input[s.pos];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
          break;
        ++s.pos;
      }
      if (start == s.pos)
        return fail(s, ErrorCode::invalid_token, "invalid TOML key");
      part.token = {start, s.pos - start, TokenType::Scalar,
                    static_cast<std::uint8_t>(detail::NativeContext::string)};
      part.name = s.input.substr(start, s.pos - start);
    }
    parts.push_back(std::move(part));
    whitespace(s, false);
    if (!at(s, '.')) return true;
    ++s.pos;
  }
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::number_form(std::string_view text) -> int {
  std::size_t pos = 0;
  auto digit = [](char c, int base) -> auto {
    int value = -1;
    if (c >= '0' && c <= '9')
      value = c - '0';
    else if (c >= 'a' && c <= 'f')
      value = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F')
      value = c - 'A' + 10;
    return value >= 0 && value < base;
  };
  auto digits = [&](int base) -> auto {
    if (pos >= text.size() || !digit(text[pos], base)) return false;
    ++pos;
    while (pos < text.size()) {
      if (digit(text[pos], base))
        ++pos;
      else if (text[pos] == '_') {
        ++pos;
        if (pos >= text.size() || !digit(text[pos], base)) return false;
        ++pos;
      } else
        break;
    }
    return true;
  };
  if (text.size() >= 2 && text[0] == '0') {
    const int base = text[1] == 'x'   ? 16
                     : text[1] == 'o' ? 8
                     : text[1] == 'b' ? 2
                                      : 0;
    if (base) {
      pos = 2;
      return digits(base) && pos == text.size() ? base : 0;
    }
  }
  if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
  if (pos >= text.size()) return 0;
  if (text[pos] == '0')
    ++pos;
  else if (!digits(10))
    return 0;
  if (pos == text.size()) return 10;
  bool floating = false;
  if (text[pos] == '.') {
    ++pos;
    floating = true;
    if (!digits(10)) return 0;
  }
  if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
    ++pos;
    floating = true;
    if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
    if (!digits(10)) return 0;
  }
  return floating && pos == text.size() ? -10 : 0;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::datetime(std::string_view text) -> bool {
  auto digits = [&](std::size_t pos, std::size_t n) -> int {
    if (pos > text.size() || n > text.size() - pos) return -1;
    int value = 0;
    for (std::size_t i = 0; i < n; ++i) {
      const char c = text[pos + i];
      if (c < '0' || c > '9') return -1;
      value = value * 10 + c - '0';
    }
    return value;
  };
  std::size_t pos = 0;
  const bool date = text.size() >= 10 && text[4] == '-' && text[7] == '-';
  if (date) {
    const int year = digits(0, 4), month = digits(5, 2), day = digits(8, 2);
    if (year < 0 || month < 1 || month > 12 || day < 1) return false;
    constexpr std::array<int, 12> days = {31, 28, 31, 30, 31, 30,
                                          31, 31, 30, 31, 30, 31};
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (day > days[month - 1] + (month == 2 && leap)) return false;
    if (text.size() == 10) return true;
    if (text[10] != 'T' && text[10] != 't' && text[10] != ' ') return false;
    pos = 11;
  }
  if (text.size() - pos < 8 || text[pos + 2] != ':' || text[pos + 5] != ':')
    return false;
  const int hour = digits(pos, 2), minute = digits(pos + 3, 2),
            second = digits(pos + 6, 2);
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
      second > 60)
    return false;
  pos += 8;
  if (pos < text.size() && text[pos] == '.') {
    ++pos;
    const auto start = pos;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
    if (pos == start) return false;
  }
  if (pos == text.size()) return true;
  if (!date) return false;
  if (text[pos] == 'Z' || text[pos] == 'z') return pos + 1 == text.size();
  if ((text[pos] != '+' && text[pos] != '-') || text.size() - pos != 6 ||
      text[pos + 3] != ':')
    return false;
  const int offset_hour = digits(pos + 1, 2), offset_minute = digits(pos + 4, 2);
  return offset_hour >= 0 && offset_hour <= 23 && offset_minute >= 0 &&
         offset_minute <= 59;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::plain_decimal(std::string_view text,
                                            std::int64_t& number) -> bool {
  if (text.empty()) return false;
  auto digits = text;
  if (text[0] == '+' || text[0] == '-') digits.remove_prefix(1);
  if (digits.empty() || digits[0] < '0' || digits[0] > '9' ||
      (digits[0] == '0' && digits.size() != 1))
    return false;
  if (text[0] == '+') text.remove_prefix(1);
  const auto* first = text.data();
  const auto* end = first + text.size();
  const auto result = std::from_chars(first, end, number);
  return result.ec == std::errc{} && result.ptr == end;
}

template <std::size_t MaxDepth>
constexpr auto Reader<MaxDepth>::scalar_delimiter(char ch) -> bool {
  switch (ch) {
    case ' ':
    case '\t':
    case '\r':
    case '\n':
    case ',':
    case '#':
    case ']':
    case '}':
      return true;
    default:
      return false;
  }
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::parse_leaf(state_type& s, std::size_t start,
                                         bool* verbatim) -> bool {
  using C = detail::NativeContext;
  if (at(s, '"') || at(s, '\'')) {
    if (!string(s, nullptr, false, verbatim)) return false;
  } else {
    while (s.pos < s.input.size() && !scalar_delimiter(s.input[s.pos])) ++s.pos;
    auto raw = s.input.substr(start, s.pos - start);
    // RFC 3339 permits a single space between a full date and its time.
    if (raw.size() == 10 && raw[4] == '-' && raw[7] == '-' && at(s, ' ') &&
        s.input.size() - s.pos >= 9 && s.input[s.pos + 3] == ':') {
      ++s.pos;
      while (s.pos < s.input.size() && !scalar_delimiter(s.input[s.pos]))
        ++s.pos;
      raw = s.input.substr(start, s.pos - start);
    }
    std::int64_t decimal = 0;
    if (plain_decimal(raw, decimal)) {
      s.scalar = decimal;
      scalar_token(s, start, C::number);
    } else if (raw == "true" || raw == "false") {
      s.scalar = raw == "true";
      scalar_token(s, start, C::boolean);
    } else if ((raw.size() >= 10 && raw[4] == '-' && raw[7] == '-') ||
               raw.find(':') != std::string_view::npos) {
      if (!datetime(raw)) {
        fail(s, ErrorCode::invalid_token, "invalid TOML date/time");
        return false;
      }
      scalar_token(s, start, C::datetime);
    } else {
      const int form = number_form(raw);
      std::string clean_buf;
      std::string_view clean = raw;
      if (raw.find('_') != std::string_view::npos) {
        clean_buf.reserve(raw.size());
        for (char c : raw)
          if (c != '_') clean_buf += c;
        clean = clean_buf;
      }
      if (form > 0) {
        std::string_view digits = clean;
        if (form != 10)
          digits.remove_prefix(2);
        else if (!digits.empty() && digits[0] == '+')
          digits.remove_prefix(1);
        std::int64_t number = 0;
        const auto result = std::from_chars(
            digits.data(), digits.data() + digits.size(), number, form);
        if (result.ec == std::errc::result_out_of_range) {
          fail(s, ErrorCode::out_of_range, "TOML integer exceeds int64");
          return false;
        }
        if (result.ec != std::errc{} ||
            result.ptr != digits.data() + digits.size()) {
          fail(s, ErrorCode::invalid_number, "invalid TOML integer");
          return false;
        }
        s.scalar = number;
      } else if (raw == "inf" || raw == "+inf" || raw == "-inf" ||
                 raw == "nan" || raw == "+nan" || raw == "-nan") {
        s.scalar =
            raw.ends_with("nan")
                ? std::numeric_limits<double>::quiet_NaN()
                : (raw.front() == '-' ? -std::numeric_limits<double>::infinity()
                                      : std::numeric_limits<double>::infinity());
      } else if (form == -10) {
        std::string_view digits = clean;
        if (digits[0] == '+') digits.remove_prefix(1);
        double number = 0;
        const auto result = std::from_chars(
            digits.data(), digits.data() + digits.size(), number);
        if (result.ec == std::errc::result_out_of_range) {
          fail(s, ErrorCode::out_of_range, "TOML float out of range");
          return false;
        }
        if (result.ec != std::errc{} ||
            result.ptr != digits.data() + digits.size()) {
          fail(s, ErrorCode::invalid_number, "invalid TOML float");
          return false;
        }
        s.scalar = number;
      } else {
        fail(s, ErrorCode::invalid_number, "invalid TOML value");
        return false;
      }
      scalar_token(s, start, C::number);
    }
  }
  return true;
}

template <std::size_t MaxDepth>
inline auto Reader<MaxDepth>::parse_value(state_type& s, std::size_t depth)
    -> std::size_t {
  whitespace(s, false);
  s.scalar = {};
  if (s.pos == s.input.size()) {
    fail(s, ErrorCode::unexpected_eof, "missing TOML value");
    return absent;
  }
  const auto start = s.pos;
  if (at(s, '[') || at(s, '{')) {
    if (depth > MaxDepth) {
      fail(s, ErrorCode::depth_limit_exceeded, "TOML container depth");
      return absent;
    }
    const bool array = at(s, '[');
    const char close = array ? ']' : '}';
    ++s.pos;
    const auto node = make_container(
        s, array ? TokenType::ArrayBegin : TokenType::ObjectBegin, start);
    whitespace(s, array);
    if (s.failure) return absent;
    while (!at(s, close)) {
      if (array) {
        const auto child = parse_value(s, depth + 1);
        if (child == absent) return absent;
        append_child(s, node, child);
      } else if (!assignment(s, node, depth))
        return absent;
      whitespace(s, array);
      if (s.failure) return absent;
      if (at(s, close)) break;
      if (!at(s, ',')) {
        fail(s, ErrorCode::unexpected_token, "expected TOML comma");
        return absent;
      }
      ++s.pos;
      whitespace(s, array);
      if (s.failure) return absent;
      if (!array && at(s, close)) {
        fail(s, ErrorCode::unexpected_token, "inline table trailing comma");
        return absent;
      }
    }
    s.container(node).end = s.pos++;
    if (!array)
      for (std::size_t i = node; i < s.nodes.size(); ++i)
        if (s.nodes[i].token.type == TokenType::ObjectBegin)
          s.container(i).sealed = true;
    return node;
  }
  bool verbatim = false;
  if (!parse_leaf(s, start, &verbatim)) return absent;
  Node node;
  node.verbatim_string = verbatim;
  node.token = s.token;
  node.scalar = s.scalar;
  node.payload = start;
  s.nodes.push_back(std::move(node));
  return s.nodes.size() - 1;
}

}  // namespace hosq::toml

namespace hosq::detail {

template <std::size_t N>
template <class State>
auto ReaderErrorAccess<toml::Reader<N>>::get(const toml::Reader<N>&,
                                             const State& state) -> ErrorState {
  return {state.failure.code};
}

template <std::size_t N>
template <class State>
void ReaderErrorAccess<toml::Reader<N>>::report(const toml::Reader<N>&,
                                                const State& state,
                                                ErrorInfo error) {
  if (state.failure.is_ok()) state.failure = error;
}

}  // namespace hosq::detail

namespace hosq::ext {

template <std::size_t N>
template <class View, class Context, class T>
auto DecodeSemanticScalar<toml::Reader<N>>::operator()(const View&,
                                                       const Context& ctx,
                                                       T& output) const -> bool {
  if constexpr (requires {
                  ctx.reader().read_semantic(ctx.reader_state(), output);
                }) {
    return ctx.reader().read_semantic(ctx.reader_state(), output);
  } else if constexpr (std::same_as<T, std::string>) {
    return ctx.reader().read_string(ctx.reader_state(), output);
  } else {
    detail::report_reader_error(
        ctx.reader(), ctx.reader_state(),
        {ErrorCode::unsupported_type,
         ctx.reader().current_token(ctx.reader_state()).offset,
         "this format has no codec for this scalar type"});
    return false;
  }
}

template <std::size_t N>
template <class T, bool Floating, class Context>
auto DecodeSemanticScalar<toml::Reader<N>>::decode_typed_number(
    const ScalarView&, const Context& ctx, T& out) const -> bool {
  if constexpr (!Floating) {
    const auto& s = ctx.reader_state();
    if (s.failure || !s.flat.active || s.token.type != TokenType::Scalar ||
        s.token.context !=
            static_cast<std::uint8_t>(detail::NativeContext::number))
      return false;
    const auto* value = std::get_if<std::int64_t>(&s.scalar);
    if (value == nullptr || !std::in_range<T>(*value)) return false;
    out = static_cast<T>(*value);
    return true;
  } else {
    const auto& s = ctx.reader_state();
    if (s.failure || !s.flat.active || s.token.type != TokenType::Scalar ||
        s.token.context !=
            static_cast<std::uint8_t>(detail::NativeContext::number))
      return false;
    const auto* value = std::get_if<double>(&s.scalar);
    return value && decode::detail::lossless_float(*value, out);
  }
}

template <std::size_t N>
template <class Elem, class Result>
auto DecodeSemanticScalar<toml::Reader<N>>::try_read_typed_array(
    Reader& reader, typename Reader::state_type& s, Result& out) -> bool {
  using Info = detail::TypedNumScalarPipeInfo<typename Elem::decoder_type>;
  if constexpr (Info::value) {
    using T = typename Info::elem_type;
    if (s.flat.active) return reader.try_read_flat_array(s, out);
    if constexpr (!Info::floating) {
      if (s.failure || s.current >= s.nodes.size() ||
          s.token.type != TokenType::ArrayBegin)
        return false;
      const auto& node = s.container(s.current);
      Result parsed;
      parsed.reserve(node.child_count);
      constexpr auto end = std::numeric_limits<std::size_t>::max();
      for (auto id = node.first_child; id != end;
           id = s.nodes[id].next_sibling) {
        const auto* number = std::get_if<std::int64_t>(&s.nodes[id].scalar);
        if (number == nullptr || !std::in_range<T>(*number)) return false;
        parsed.push_back(static_cast<T>(*number));
      }
      // Scalar children occupy exactly one event each. Leave the cursor on
      // the closing token, as the generic element loop would.
      s.cursor += node.child_count;
      (void)reader.next_token(s);
      out = std::move(parsed);
      return true;
    }
  }
  return false;
}

template <class Field, bool Root>
consteval auto toml_flat_field() -> bool {
  using E = std::remove_cvref_t<Field>;
  if constexpr (detail::ConstKeyEntryT<E> && !detail::has_field_aliases_v<E>) {
    using P = typename E::value_type::decoder_type;
    if constexpr (Root && TomlFlatCollection<P>::value) {
      using Row = typename TomlFlatCollection<P>::info::row;
      using Tuple = decltype(detail::as_tuple(std::declval<Row&>()));
      return []<class... RowField>(std::tuple<RowField...>*) -> bool {
        return (toml_flat_field<RowField, false>() && ...);
      }(static_cast<Tuple*>(nullptr));
    }
    return toml_flat_builtin<P> || TomlFlatOnce<P>::value;
  }
  return false;
}

template <class Field>
consteval auto toml_flat_collection_field() -> bool {
  using E = std::remove_cvref_t<Field>;
  if constexpr (detail::ConstKeyEntryT<E>) {
    return TomlFlatCollection<typename E::value_type::decoder_type>::value;
  }
  return false;
}

template <class T>
consteval auto toml_flat_schema() -> bool {
  if constexpr (detail::ObjectSchemaT<T>) {
    using Tuple = decltype(detail::as_tuple(std::declval<T&>()));
    return []<class... Field>(std::tuple<Field...>*) -> bool {
      return (toml_flat_collection_field<Field>() || ...) &&
             (toml_flat_field<Field, true>() && ...);
    }(static_cast<Tuple*>(nullptr));
  }
  return false;
}

template <std::size_t N>
template <class T>
  requires(toml_flat_schema<T>())
auto EntryInput<toml::Reader<N>>::prepare_document(
    Reader& reader, typename Reader::state_type& s, std::string_view in) const
    -> bool {
  using Fields = decltype(detail::as_tuple(std::declval<T&>()));
  return [&]<class... Field>(std::tuple<Field...>*) -> bool {
    constexpr auto group_count =
        (std::size_t{0} + ... +
         std::size_t(toml_flat_collection_field<Field>()));
    if constexpr (group_count == 1 && sizeof...(Field) <= 64) {
      using RootKeys =
          meta::detail::KeyMetadata<std::remove_cvref_t<Field>::key_literal...>;
      const auto try_one = [&]<class F>() -> bool {
        if constexpr (toml_flat_collection_field<F>()) {
          using E = std::remove_cvref_t<F>;
          using P = typename E::value_type::decoder_type;
          using Row = typename TomlFlatCollection<P>::info::row;
          using RFields = decltype(detail::as_tuple(std::declval<Row&>()));
          return [&]<class... RF>(std::tuple<RF...>*) -> bool {
            if constexpr (sizeof...(RF) <= 64) {
              using RowKeys = meta::detail::KeyMetadata<
                  std::remove_cvref_t<RF>::key_literal...>;
              if (reader
                      .template prepare_ordinary_stream<RootKeys, RowKeys, true>(
                          s, in, E::key_literal.view()))
                return true;
              if constexpr (TomlFlatCollection<P>::preflight_table_arrays)
                return reader.prepare_flat_document(s, in);
              return false;
            }
            return false;
          }(static_cast<RFields*>(nullptr));
        }
        return false;
      };
      return (try_one.template operator()<Field>() || ...);
    }
    return false;
  }(static_cast<Fields*>(nullptr));
}

template <std::size_t N>
template <StringLiteral Key, class Value>
  requires(
      detail::IsOwnedTypedStringPipeline<typename Value::decoder_type>::value)
auto EntryInput<toml::Reader<N>>::decode(Value& value, Reader& reader,
                                         typename Reader::state_type& s) const
    -> bool {
  return reader.template try_read_inline_string<Key>(
      s, [&](std::string&& decoded) -> auto {
        value.value() = std::move(decoded);
      });
}

template <std::size_t N>
template <class... Entries, class Fallback>
  requires((detail::ConstKeyEntryT<Entries> && ...))
HOSQ_ALWAYS_INLINE auto EntryInput<toml::Reader<N>>::decode_ordered_entries(
    std::tuple<Entries&...>& entries, Reader& reader,
    typename Reader::state_type& s, Fallback&, std::size_t* prefix) const
    -> bool {
  auto read_next_declared_member = [&]<class Field>(Field& field)
                                       HOSQ_ALWAYS_INLINE_ATTR -> bool {
    constexpr auto key = Field::key_literal;
    auto& value = detail::EntryAccess::value_elem(field);
    bool handled = false;
    if constexpr (requires {
                    this->template decode<Field::key_literal>(value, reader, s);
                  })
      handled = this->template decode<Field::key_literal>(value, reader, s);
    if (!handled) {
      if (!reader.template try_read_const_member<key>(s)) return false;
      auto ctx = Decoder<Reader>::make_decode_context(value, reader, s);
      (void)detail::invoke_required_decode(value, ctx);
    }
    if (s.failure) return false;
    ++*prefix;
    return true;
  };
  return std::apply(
             [&](auto&... fields) -> auto {
               return (read_next_declared_member(fields) && ...);
             },
             entries) &&
         reader.try_end_inline_object(s);
}

template <std::size_t N>
template <class Value>
  requires(
      TomlFlatCollection<typename Value::decoder_type>::value ||
      detail::IsOwnedTypedStringPipeline<typename Value::decoder_type>::value)
auto EntryInput<toml::Reader<N>>::decode_named_match(
    Value& value, Reader& reader, typename Reader::state_type& s) const -> bool {
  if constexpr (TomlFlatCollection<typename Value::decoder_type>::value &&
                requires { value.value().clear(); }) {
    if (reader.stream_collection_pending(s)) {
      if (!reader.next_token(s)) return true;
      auto& rows = value.value();
      rows.clear();
      while (reader.next_token(s)) {
        if (s.token.type == TokenType::ArrayEnd) return true;
        auto& row = rows.emplace_back();
        const auto error = Decoder<Reader>::decode_nested(row, reader, s,
                                                          {.error_path = false});
        if (error) {
          if (!s.failure) reader.report_error(s, error);
          return true;
        }
      }
      return true;
    }
  }
  if constexpr (detail::IsOwnedTypedStringPipeline<
                    typename Value::decoder_type>::value) {
    if (reader.try_read_matched_inline_string(
            s, [&](std::string&& decoded) -> void {
              value.value() = std::move(decoded);
            }))
      return true;
    return reader.try_read_flat_plain_string(
        s, [&](std::string_view plain) -> void { value.value().assign(plain); });
  }
  return false;
}

template <std::size_t Depth>
template <class Context>
auto UnescapeString<toml::Reader<Depth>, Format::toml>::operator()(
    std::string input, const Context& ctx) const -> std::string {
  // Bare keys already consist of their semantic bytes.
  if (input.empty() || (input.front() != '"' && input.front() != '\''))
    return input;
  std::string output;
  toml::string_codec::Cursor cursor{.input = input};
  if (!toml::string_codec::parse(cursor, &output) ||
      cursor.pos != input.size()) {
    detail::report_reader_error(
        ctx.reader(), ctx.reader_state(),
        {ErrorCode::invalid_escape,
         ctx.reader().current_token(ctx.reader_state()).offset,
         "invalid TOML string representation"});
    return {};
  }
  return output;
}

template <std::size_t N>
template <class T>
  requires(::hosq::detail::ElemT<T> &&
           std::same_as<typename T::storage_type, Dom>)
auto EntryInput<toml::Reader<N>>::prepare_document(
    Reader&, typename Reader::state_type& s, std::string_view in) const -> bool {
  s = {};
  s.input = in;
  s.dom_direct = true;
  return true;
}

template <std::size_t N>
template <class T, TryPhase Phase>
auto DecodeDom<toml::Reader<N>>::operator()(const ObjectView&,
                                            DecodeContext<T, Reader, Phase>& ctx,
                                            std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N>
template <class T, TryPhase Phase>
auto DecodeDom<toml::Reader<N>>::operator()(const ArrayView&,
                                            DecodeContext<T, Reader, Phase>& ctx,
                                            std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N>
template <class T, TryPhase Phase>
auto DecodeDom<toml::Reader<N>>::operator()(const ScalarView&,
                                            DecodeContext<T, Reader, Phase>& ctx,
                                            std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N>
template <class T, TryPhase Phase>
auto DecodeDom<toml::Reader<N>>::operator()(
    const ScalarView&, const DecodeContext<T, Reader, Phase>& ctx,
    std::size_t max_depth) const -> Dom {
  auto& reader = const_cast<Reader&>(ctx.reader());
  auto& s = const_cast<typename Reader::state_type&>(ctx.reader_state());
  return capture(reader, s, max_depth);
}

template <std::size_t N>
template <class T, TryPhase Phase>
auto DecodeDom<toml::Reader<N>>::operator()(DecodeContext<T, Reader, Phase>& ctx,
                                            std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N>
auto DecodeDom<toml::Reader<N>>::capture(Reader& reader,
                                         typename Reader::state_type& s,
                                         std::size_t max_depth) -> Dom {
  if (s.failure) return {};

  auto fallback = [&]() -> Dom {
    ::hosq::detail::DomData data;
    std::string scratch;
    if (!::hosq::detail::append_dom_value(data, reader, s, 0, max_depth,
                                          scratch))
      return {};
    return ::hosq::detail::DomInternalAccess::make(std::move(data));
  };

  if (s.dom_direct) {
    const std::string_view in = s.input;
    const std::size_t eff_max_depth = std::min(max_depth, N);
    auto try_direct = [&]() -> Dom {
      if (eff_max_depth == 0) return {};
      if (::hosq::detail::invalid_utf8_offset(in) != in.size()) return {};

      ::hosq::detail::DomData data;
      if (in.size() >= 64) {
        data.nodes.reserve(in.size() / 8 + 16);
        data.arena.reserve(in.size() / 2);
      }

      const char* p = in.data();
      const char* const base = p;
      const char* const end = p + in.size();

      auto skip_hspace = [&]() noexcept -> auto {
        while (p < end && (*p == ' ' || *p == '\t')) ++p;
      };
      auto skip_ws_and_comments = [&]() -> bool {
        for (;;) {
          while (p < end && (*p == ' ' || *p == '\t' || *p == '\n')) ++p;
          if (p < end && *p == '\r') {
            if (p + 1 >= end || p[1] != '\n') return false;
            p += 2;
            continue;
          }
          if (p < end && *p == '#') {
            ++p;
            while (p < end && *p != '\n') {
              const auto c = static_cast<unsigned char>(*p);
              if (c == '\r') {
                if (p + 1 >= end || p[1] != '\n') return false;
                break;
              }
              if ((c < 0x20 && c != '\t') || c == 0x7f) return false;
              ++p;
            }
            continue;
          }
          return true;
        }
      };
      auto skip_line_end = [&]() -> bool {
        skip_hspace();
        if (p == end) return true;
        if (*p == '#') {
          ++p;
          while (p < end && *p != '\n') {
            const auto c = static_cast<unsigned char>(*p);
            if (c == '\r') {
              if (p + 1 >= end || p[1] != '\n') return false;
              p += 2;
              return true;
            }
            if ((c < 0x20 && c != '\t') || c == 0x7f) return false;
            ++p;
          }
          if (p < end) ++p;
          return true;
        }
        if (*p == '\n') {
          ++p;
          return true;
        }
        if (*p == '\r') {
          if (p + 1 >= end || p[1] != '\n') return false;
          p += 2;
          return true;
        }
        return false;
      };
      auto is_bare_key_char = [](unsigned char c) noexcept -> bool {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
      };

      auto push_leaf = [&](DomKind kind, std::uint8_t aux, std::uint32_t count,
                           std::uint64_t payload) -> auto {
        const auto next = static_cast<std::uint32_t>(data.nodes.size() + 1);
        data.nodes.push_back({.kind = kind,
                              .aux = aux,
                              .next_sibling = next,
                              .count = count,
                              .payload = payload});
      };

      auto parse_basic_str = [&]() -> bool {
        const std::size_t off = data.arena.size();
        toml::string_codec::Cursor cur{
            .input = in, .pos = static_cast<std::size_t>(p - base)};
        if (!toml::string_codec::try_basic_string(cur, &data.arena))
          return false;
        p = base + cur.pos;
        const std::size_t len = data.arena.size() - off;
        push_leaf(DomKind::String, 0, static_cast<std::uint32_t>(len),
                  static_cast<std::uint64_t>(off));
        return true;
      };

      auto parse_key = [&]() -> std::pair<bool, std::string_view> {
        if (p >= end) return {false, {}};
        if (*p == '"') {
          const std::size_t off = data.arena.size();
          if (!parse_basic_str()) return {false, {}};
          return {true, std::string_view(data.arena.data() + off,
                                         data.arena.size() - off)};
        }
        const char* start = p;
        while (p < end && is_bare_key_char(static_cast<unsigned char>(*p))) ++p;
        if (p == start) return {false, {}};
        const auto len = static_cast<std::size_t>(p - start);
        const auto off = data.append_bytes(start, len);
        push_leaf(DomKind::String, 0, static_cast<std::uint32_t>(len), off);
        return {true, std::string_view(data.arena.data() + off, len)};
      };

      auto is_val_delim = [](char c) noexcept -> bool {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',' ||
               c == ']' || c == '}' || c == '#';
      };

      auto parse_number = [&]() -> bool {
        const char* const start = p;
        bool neg = false;
        if (*p == '-' || *p == '+') {
          neg = *p == '-';
          if (++p == end) return false;
        }
        if (*p == 'i') {
          if (end - p >= 3 && p[1] == 'n' && p[2] == 'f' &&
              (p + 3 == end || is_val_delim(p[3]))) {
            p += 3;
            const double d = neg ? -std::numeric_limits<double>::infinity()
                                 : std::numeric_limits<double>::infinity();
            push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
            return true;
          }
          return false;
        }
        if (*p == 'n') {
          if (end - p >= 3 && p[1] == 'a' && p[2] == 'n' &&
              (p + 3 == end || is_val_delim(p[3]))) {
            p += 3;
            const double d = std::numeric_limits<double>::quiet_NaN();
            push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
            return true;
          }
          return false;
        }
        if (*p == '0') {
          ++p;
          if (p == end || is_val_delim(*p)) {
            push_leaf(DomKind::Int64, 0, 0, 0);
            return true;
          }
          if (*p != '.' && *p != 'e' && *p != 'E') return false;
        } else if (static_cast<unsigned char>(*p - '1') <= 8) {
          std::uint64_t acc = static_cast<unsigned char>(*p++ - '0');
          bool overflow = false;
          while (p < end) {
            const unsigned d = static_cast<unsigned char>(*p - '0');
            if (d > 9) break;
            if (acc > (std::numeric_limits<std::uint64_t>::max() - d) / 10)
              overflow = true;
            else
              acc = acc * 10 + d;
            ++p;
          }
          if (p == end || is_val_delim(*p)) {
            if (overflow) return false;
            if (neg) {
              if (acc > static_cast<std::uint64_t>(
                            std::numeric_limits<std::int64_t>::max()) +
                            1ULL)
                return false;
              push_leaf(DomKind::Int64, 0, 0,
                        static_cast<std::uint64_t>(0ULL - acc));
            } else {
              if (acc > static_cast<std::uint64_t>(
                            std::numeric_limits<std::int64_t>::max()))
                return false;
              push_leaf(DomKind::Int64, 0, 0, acc);
            }
            return true;
          }
          if (*p != '.' && *p != 'e' && *p != 'E') return false;
        } else {
          return false;
        }
        // Floating-point number.
        const char* fstart = (*start == '+') ? start + 1 : start;
        if (*p == '.') {
          ++p;
          if (p >= end || static_cast<unsigned char>(*p - '0') > 9) return false;
          while (p < end && static_cast<unsigned char>(*p - '0') <= 9) ++p;
        }
        if (p < end && (*p == 'e' || *p == 'E')) {
          ++p;
          if (p < end && (*p == '+' || *p == '-')) ++p;
          if (p >= end || static_cast<unsigned char>(*p - '0') > 9) return false;
          while (p < end && static_cast<unsigned char>(*p - '0') <= 9) ++p;
        }
        if (p < end && !is_val_delim(*p)) return false;
        double d{};
        const auto res =
            ::hosq::detail::number_from_chars<double, true>(fstart, p, d);
        if (res.ec != std::errc{} || res.ptr != p) return false;
        push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
        return true;
      };

      auto parse_value = [&](auto&& self, std::size_t depth) -> bool {
        if (p >= end) return false;
        const char c = *p;
        if (c == '"') return parse_basic_str();
        if (c == '[') {
          if (depth >= eff_max_depth) [[unlikely]]
            return false;
          ++p;
          const auto cidx = static_cast<std::uint32_t>(data.nodes.size());
          data.nodes.push_back({.kind = DomKind::Array});
          std::uint32_t count = 0;
          std::uint32_t last = ::hosq::detail::kDomNullIdx;
          if (!skip_ws_and_comments()) return false;
          if (p < end && *p == ']') {
            ++p;
            data.nodes[cidx].count = 0;
            data.nodes[cidx].payload = ::hosq::detail::dom_pack_children(
                ::hosq::detail::kDomNullIdx, ::hosq::detail::kDomNullIdx);
            data.nodes[cidx].next_sibling = cidx + 1;
            return true;
          }
          for (;;) {
            last = static_cast<std::uint32_t>(data.nodes.size());
            if (!self(self, depth + 1)) return false;
            ++count;
            if (!skip_ws_and_comments()) return false;
            if (p >= end) return false;
            if (*p == ',') {
              ++p;
              if (!skip_ws_and_comments()) return false;
              if (p < end && *p == ']') {
                ++p;
                break;
              }
              continue;
            }
            if (*p == ']') {
              ++p;
              break;
            }
            return false;
          }
          data.nodes[last].next_sibling = ::hosq::detail::kDomNullIdx;
          data.nodes[cidx].count = count;
          data.nodes[cidx].payload =
              ::hosq::detail::dom_pack_children(cidx + 1, last);
          data.nodes[cidx].next_sibling =
              static_cast<std::uint32_t>(data.nodes.size());
          return true;
        }
        if (c == '{') {
          if (depth >= eff_max_depth) [[unlikely]]
            return false;
          ++p;
          const auto cidx = static_cast<std::uint32_t>(data.nodes.size());
          data.nodes.push_back({.kind = DomKind::Object});
          std::uint32_t count = 0;
          std::uint32_t last = ::hosq::detail::kDomNullIdx;
          skip_hspace();
          if (p < end && *p == '}') {
            ++p;
            data.nodes[cidx].count = 0;
            data.nodes[cidx].payload = ::hosq::detail::dom_pack_children(
                ::hosq::detail::kDomNullIdx, ::hosq::detail::kDomNullIdx);
            data.nodes[cidx].next_sibling = cidx + 1;
            return true;
          }
          std::array<std::pair<std::uint64_t, std::uint32_t>, 16> small_keys{};
          for (;;) {
            const auto kidx = static_cast<std::uint32_t>(data.nodes.size());
            auto [ok, ksv] = parse_key();
            if (!ok) return false;
            if (count < 16) {
              const auto& kn = data.nodes[kidx];
              for (std::uint32_t j = 0; j < count; ++j) {
                const auto prev =
                    std::string_view(data.arena.data() + small_keys[j].first,
                                     small_keys[j].second);
                if (prev == ksv) return false;
              }
              small_keys[count] = {kn.payload, kn.count};
            } else {
              return false;  // Wide inline table: fall back to full index.
            }
            skip_hspace();
            if (p >= end || *p != '=') return false;
            ++p;
            skip_hspace();
            last = static_cast<std::uint32_t>(data.nodes.size());
            if (!self(self, depth + 1)) return false;
            ++count;
            skip_hspace();
            if (p >= end) return false;
            if (*p == ',') {
              ++p;
              skip_hspace();
              continue;
            }
            if (*p == '}') {
              ++p;
              break;
            }
            return false;
          }
          data.nodes[last].next_sibling = ::hosq::detail::kDomNullIdx;
          data.nodes[cidx].count = count;
          data.nodes[cidx].payload =
              ::hosq::detail::dom_pack_children(cidx + 1, last);
          data.nodes[cidx].next_sibling =
              static_cast<std::uint32_t>(data.nodes.size());
          return true;
        }
        if (c == 't') {
          if (end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
              (p + 4 == end || is_val_delim(p[4]))) {
            p += 4;
            push_leaf(DomKind::Bool, 1, 0, 0);
            return true;
          }
          return false;
        }
        if (c == 'f') {
          if (end - p >= 5 && std::memcmp(p, "false", 5) == 0 &&
              (p + 5 == end || is_val_delim(p[5]))) {
            p += 5;
            push_leaf(DomKind::Bool, 0, 0, 0);
            return true;
          }
          return false;
        }
        if (c == '-' || c == '+' || c == 'i' || c == 'n' ||
            static_cast<unsigned char>(c - '0') <= 9) {
          return parse_number();
        }
        return false;
      };

      const auto root_idx = static_cast<std::uint32_t>(data.nodes.size());
      data.nodes.push_back({.kind = DomKind::Object});
      std::uint32_t root_count = 0;
      std::uint32_t root_last = ::hosq::detail::kDomNullIdx;
      std::array<std::pair<std::uint64_t, std::uint32_t>, 16> root_keys{};

      for (;;) {
        if (!skip_ws_and_comments()) return {};
        if (p == end) break;
        if (*p == '[') return {};  // Table header: fall back to full index.
        const auto kidx = static_cast<std::uint32_t>(data.nodes.size());
        auto [ok, ksv] = parse_key();
        if (!ok) return {};
        if (root_count < 16) {
          const auto& kn = data.nodes[kidx];
          for (std::uint32_t j = 0; j < root_count; ++j) {
            const auto prev = std::string_view(
                data.arena.data() + root_keys[j].first, root_keys[j].second);
            if (prev == ksv) return {};
          }
          root_keys[root_count] = {kn.payload, kn.count};
        } else {
          return {};  // Wide root table: fall back to full index.
        }
        skip_hspace();
        if (p >= end || *p != '=') return {};
        ++p;
        skip_hspace();
        root_last = static_cast<std::uint32_t>(data.nodes.size());
        if (!parse_value(parse_value, 1)) return {};
        if (!skip_line_end()) return {};
        ++root_count;
      }

      if (root_count == 0) {
        data.nodes[root_idx].payload = ::hosq::detail::dom_pack_children(
            ::hosq::detail::kDomNullIdx, ::hosq::detail::kDomNullIdx);
      } else {
        data.nodes[root_last].next_sibling = ::hosq::detail::kDomNullIdx;
        data.nodes[root_idx].count = root_count;
        data.nodes[root_idx].payload =
            ::hosq::detail::dom_pack_children(root_idx + 1, root_last);
      }
      data.nodes[0].next_sibling = ::hosq::detail::kDomNullIdx;
      return ::hosq::detail::DomInternalAccess::make(std::move(data));
    };

    if (auto dom = try_direct(); !dom.empty()) {
      s.dom_direct = false;
      s.cursor = 0;
      s.events.clear();
      s.token = {in.size(), 0, TokenType::ObjectEnd, 0};
      return dom;
    }

    // Fall back to full indexed TOML parser.
    reader.reset(s, in);
    if (s.failure) return {};
    if (!reader.next_token(s)) return {};
  }

  const bool is_obj = s.token.type == TokenType::ObjectBegin;
  const bool is_arr = s.token.type == TokenType::ArrayBegin;
  if ((!is_obj && !is_arr) || s.flat.active || s.current == Reader::absent ||
      max_depth == 0)
    return fallback();

  ::hosq::detail::DomData data;
  if (s.nodes.size() >= 16) {
    data.nodes.reserve(s.nodes.size() + 16);
    data.arena.reserve(s.input.size() / 2);
  }
  std::string scratch;

  auto push_leaf2 = [&](DomKind kind, std::uint8_t aux, std::uint32_t count,
                        std::uint64_t payload) -> auto {
    const auto next = static_cast<std::uint32_t>(data.nodes.size() + 1);
    data.nodes.push_back({.kind = kind,
                          .aux = aux,
                          .next_sibling = next,
                          .count = count,
                          .payload = payload});
  };

  auto convert = [&](auto&& self, std::size_t node_idx,
                     std::size_t depth) -> bool {
    const auto& node = s.nodes[node_idx];
    if (node.token.type == TokenType::ObjectBegin ||
        node.token.type == TokenType::ArrayBegin) {
      if (depth >= max_depth) [[unlikely]]
        return false;
      const bool obj = node.token.type == TokenType::ObjectBegin;
      const auto& cont = s.container(node_idx);
      const auto cidx = static_cast<std::uint32_t>(data.nodes.size());
      data.nodes.push_back({.kind = obj ? DomKind::Object : DomKind::Array});
      std::uint32_t count = 0;
      std::uint32_t last = ::hosq::detail::kDomNullIdx;
      for (std::size_t child = cont.first_child; child != Reader::absent;
           child = s.nodes[child].next_sibling) {
        if (obj) {
          const auto& mem = s.member_data(child);
          const auto off = data.append_bytes(mem.key.data(), mem.key.size());
          push_leaf2(DomKind::String, 0,
                     static_cast<std::uint32_t>(mem.key.size()), off);
          last = static_cast<std::uint32_t>(data.nodes.size());
          if (!self(self, mem.value, depth + 1)) return false;
        } else {
          last = static_cast<std::uint32_t>(data.nodes.size());
          if (!self(self, child, depth + 1)) return false;
        }
        ++count;
      }
      if (count == 0) {
        data.nodes[cidx].payload = ::hosq::detail::dom_pack_children(
            ::hosq::detail::kDomNullIdx, ::hosq::detail::kDomNullIdx);
      } else {
        data.nodes[last].next_sibling = ::hosq::detail::kDomNullIdx;
        data.nodes[cidx].count = count;
        data.nodes[cidx].payload =
            ::hosq::detail::dom_pack_children(cidx + 1, last);
      }
      data.nodes[cidx].next_sibling =
          static_cast<std::uint32_t>(data.nodes.size());
      return true;
    }

    using C = ::hosq::detail::NativeContext;
    switch (static_cast<C>(node.token.context)) {
      case C::boolean:
        push_leaf2(
            DomKind::Bool,
            static_cast<std::uint8_t>(std::get<bool>(node.scalar) ? 1 : 0), 0,
            0);
        return true;
      case C::number:
        if (const auto* i = std::get_if<std::int64_t>(&node.scalar)) {
          push_leaf2(DomKind::Int64, 0, 0, std::bit_cast<std::uint64_t>(*i));
          return true;
        }
        if (const auto* d = std::get_if<double>(&node.scalar)) {
          push_leaf2(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(*d));
          return true;
        }
        return false;
      case C::string: {
        if (node.verbatim_string) {
          const auto sv = s.input.substr(node.token.offset, node.token.length);
          const auto off = data.append_bytes(sv.data(), sv.size());
          push_leaf2(DomKind::String, 0, static_cast<std::uint32_t>(sv.size()),
                     off);
          return true;
        }
        scratch.clear();
        toml::string_codec::Cursor cursor{s.input, node.payload};
        if (!toml::string_codec::try_basic_string(cursor, &scratch) &&
            !toml::string_codec::parse(cursor, &scratch))
          return false;
        const auto off = data.append_bytes(scratch.data(), scratch.size());
        push_leaf2(DomKind::String, 0,
                   static_cast<std::uint32_t>(scratch.size()), off);
        return true;
      }
      default:
        return false;
    }
  };

  if (!convert(convert, s.current, 0)) return fallback();
  data.nodes[0].next_sibling = ::hosq::detail::kDomNullIdx;

  // Advance event cursor past the matching container close event.
  if (s.current == 0 && !s.events.empty() &&
      s.events.back().type == TokenType::ObjectEnd) {
    s.cursor = s.events.size();
    s.current = 0;
    s.token = {s.container(0).end, 0, TokenType::ObjectEnd, 0};
  } else {
    std::size_t depth = 1;
    while (s.cursor < s.events.size() && depth > 0) {
      const auto ev = s.events[s.cursor++];
      if (ev.type == TokenType::ObjectBegin ||
          ev.type == TokenType::ArrayBegin) {
        ++depth;
      } else if (ev.type == TokenType::ObjectEnd ||
                 ev.type == TokenType::ArrayEnd) {
        --depth;
        if (depth == 0) {
          s.current = ev.node;
          s.token = {s.container(ev.node).end, 0, ev.type, 0};
        }
      }
    }
  }

  return ::hosq::detail::DomInternalAccess::make(std::move(data));
}

namespace toml_direct_detail {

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
  static consteval auto check() -> bool {
    if constexpr (detail::TypedNumScalarPipeInfo<Pipe, true>::value) {
      return true;
    } else if constexpr (detail::IsOwnedTypedStringPipeline<Pipe>::value) {
      return true;
    } else if constexpr (is_direct_bool_pipe<Pipe>) {
      return true;
    } else if constexpr (IsDirectContainerPipe<Pipe>::value) {
      return true;
    } else if constexpr (IsDirectObjectPipe<Pipe>::value) {
      return true;
    } else {
      return false;
    }
  }

  static constexpr bool value = check();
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
struct DirectParser {
  const char* p;
  const char* const end;

  static constexpr auto is_bare_key_char(unsigned char c) noexcept -> bool {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
  }

  static constexpr auto is_val_delim(char c) noexcept -> bool {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '#' ||
           c == ',' || c == ']' || c == '}';
  }

  HOSQ_ALWAYS_INLINE void skip_hspace() noexcept {
    while (p < end && (*p == ' ' || *p == '\t')) ++p;
  }

  auto skip_ws_and_comments() noexcept -> bool {
    while (p < end) {
      const char c = *p;
      if (c == ' ' || c == '\t' || c == '\n') {
        ++p;
      } else if (c == '\r') {
        if (p + 1 >= end || p[1] != '\n') return false;
        p += 2;
      } else if (c == '#') {
        ++p;
        while (p < end && *p != '\n' && *p != '\r') {
          const auto b = static_cast<unsigned char>(*p++);
          if ((b < 0x20 && b != '\t') || b == 0x7f || b >= 0x80) return false;
        }
      } else {
        break;
      }
    }
    return true;
  }

  auto skip_line_end() noexcept -> bool {
    skip_hspace();
    if (p < end && *p == '#') {
      ++p;
      while (p < end && *p != '\n' && *p != '\r') {
        const auto b = static_cast<unsigned char>(*p++);
        if ((b < 0x20 && b != '\t') || b == 0x7f || b >= 0x80) return false;
      }
    }
    if (p == end) return true;
    if (*p == '\r') {
      if (p + 1 >= end || p[1] != '\n') return false;
      p += 2;
      return true;
    }
    if (*p == '\n') {
      ++p;
      return true;
    }
    return false;
  }

  // Scan a single-line plain basic string "..." without escapes.
  HOSQ_ALWAYS_INLINE auto scan_plain_basic_string(std::string_view& out) noexcept
      -> bool {
    if (p >= end || *p != '"') return false;
    if (p + 2 < end && p[1] == '"' && p[2] == '"') return false;  // multiline
    ++p;
    const char* const start = p;
    const std::size_t rem = static_cast<std::size_t>(end - p);
    if (rem >= 16) {
      p += ::hosq::detail::string_codec::find_plain_prefix_simd<true>(p, rem);
      if (p < end && *p == '"') {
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
        if ((c < 0x20 && c != '\t') || c == '\\' || c == 0x7f) return false;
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

  HOSQ_ALWAYS_INLINE auto scan_key(std::string_view& out) noexcept -> bool {
    if (p >= end) return false;
    if (*p == '"') return scan_plain_basic_string(out);
    if (!is_bare_key_char(static_cast<unsigned char>(*p))) return false;
    const char* const start = p++;
    while (p < end && is_bare_key_char(static_cast<unsigned char>(*p))) ++p;
    out = std::string_view(start, static_cast<std::size_t>(p - start));
    return true;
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
    } else if (*cur == '+') {
      ++cur;
    }
    if (cur >= end) return false;
    const unsigned first = static_cast<unsigned char>(*cur) - '0';
    if (first > 9) return false;
    std::uint64_t acc = first;
    ++cur;
    if (first == 0) {
      if (cur < end && !is_val_delim(*cur)) return false;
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
      if (cur < end && !is_val_delim(*cur)) return false;
    }
    if constexpr (std::is_signed_v<T>) {
      if (neg) {
        const auto max_mag =
            static_cast<std::uint64_t>(std::numeric_limits<T>::max()) + 1ULL;
        if (acc > max_mag) return false;
        out = static_cast<T>(-static_cast<std::int64_t>(acc));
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
    const char* cur = p;
    if (*cur == '+') {
      ++cur;
      if (cur >= end || *cur == '-') return false;
    }
    double d = 0.0;
#if HOSQ_USE_FAST_FLOAT
    const auto res =
        fast_float::from_chars(cur, end, d, fast_float::chars_format::json);
#else
    const char* chk = cur;
    if (*chk == '-') ++chk;
    if (chk >= end || static_cast<unsigned char>(*chk) - '0' > 9u) return false;
    if (*chk == '0' && chk + 1 < end &&
        static_cast<unsigned char>(chk[1]) - '0' <= 9u)
      return false;
    const auto res =
        ::hosq::detail::number_from_chars<double, true>(cur, end, d);
    if (res.ptr > cur && res.ptr[-1] == '.') return false;
#endif
    if (res.ec != std::errc{} || !std::isfinite(d) ||
        (res.ptr < end && !is_val_delim(*res.ptr))) [[unlikely]]
      return false;
    if (!decode::detail::lossless_float(d, out)) [[unlikely]]
      return false;
    p = res.ptr;
    return true;
  }

  HOSQ_ALWAYS_INLINE auto parse_bool(bool& out) noexcept -> bool {
    if (end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
        (p + 4 == end || is_val_delim(p[4]))) {
      out = true;
      p += 4;
      return true;
    }
    if (end - p >= 5 && std::memcmp(p, "false", 5) == 0 &&
        (p + 5 == end || is_val_delim(p[5]))) {
      out = false;
      p += 5;
      return true;
    }
    return false;
  }

  template <class Pipe, class Storage>
  auto parse_elem_storage(Storage& out, std::size_t depth) -> bool {
    if constexpr (detail::TypedNumScalarPipeInfo<Pipe, true>::value) {
      using Info = detail::TypedNumScalarPipeInfo<Pipe, true>;
      if constexpr (Info::floating)
        return parse_float(out);
      else
        return parse_int(out);
    } else if constexpr (detail::IsOwnedTypedStringPipeline<Pipe>::value) {
      std::string_view sv;
      if (!scan_plain_basic_string(sv)) return false;
      out.assign(sv.data(), sv.size());
      return true;
    } else if constexpr (is_direct_bool_pipe<Pipe>) {
      return parse_bool(out);
    } else if constexpr (::hosq::detail::ObjectSchemaT<Storage>) {
      return parse_inline_object(out, depth);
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

  template <class Elem, class Vec>
  auto parse_array(Vec& out, std::size_t depth) -> bool {
    if (depth >= MaxDepth || p >= end || *p != '[') return false;
    ++p;
    if (!skip_ws_and_comments()) return false;
    if (p < end && *p == ']') {
      ++p;
      return true;
    }
    out.reserve(8);
    using Pipe = typename Elem::decoder_type;
    for (;;) {
      auto& slot = out.emplace_back();
      if (!parse_elem_storage<Pipe>(slot, depth + 1)) return false;
      if (!skip_ws_and_comments()) return false;
      if (p >= end) return false;
      if (*p == ',') {
        ++p;
        if (!skip_ws_and_comments()) return false;
        if (p < end && *p == ']') {
          ++p;
          return true;
        }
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
    skip_hspace();
    if (p < end && *p == '}') {
      ++p;
      return true;
    }
    out.reserve(16);
    ::hosq::detail::LazyScalarKeyIndex key_index;
    bool strictly_sorted = true;
    auto get_key = [&](std::size_t i) -> const auto& {
      return out.entries()[i].first;
    };
    for (;;) {
      std::string_view ksv;
      if (!scan_key(ksv)) return false;
      skip_hspace();
      if (p >= end || *p != '=') return false;
      ++p;
      skip_hspace();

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

      std::string_view vsv;
      if (!scan_plain_basic_string(vsv)) return false;
      const std::size_t idx = out.size();
      auto& entry = out.entries().emplace_back();
      entry.first.assign(ksv.data(), ksv.size());
      entry.second.assign(vsv.data(), vsv.size());
      if (!strictly_sorted) key_index.on_insert(idx, pr, get_key);

      skip_hspace();
      if (p >= end) return false;
      if (*p == ',') {
        ++p;
        skip_hspace();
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
  auto parse_inline_object(Obj& obj, std::size_t depth) -> bool {
    if (depth >= MaxDepth || p >= end || *p != '{') return false;
    ++p;
    skip_hspace();
    auto tup = ::hosq::detail::as_tuple(obj);
    constexpr std::size_t kCount = std::tuple_size_v<decltype(tup)>;
    constexpr std::uint64_t required_mask = [&]<std::size_t... I>(
                                                std::index_sequence<I...>) {
      std::uint64_t m = 0;
      ((m |=
        (::hosq::detail::IsOmitAbsentField<
             std::remove_cvref_t<std::tuple_element_t<I, decltype(tup)>>>::value
             ? std::uint64_t{0}
             : (std::uint64_t{1} << I))),
       ...);
      return m;
    }(std::make_index_sequence<kCount>{});

    std::uint64_t seen = 0;
    if (p < end && *p == '}') {
      ++p;
      return (seen & required_mask) == required_mask;
    }
    for (;;) {
      std::string_view ksv;
      if (!scan_key(ksv)) return false;
      skip_hspace();
      if (p >= end || *p != '=') return false;
      ++p;
      skip_hspace();

      bool matched = false;
      bool field_ok = false;
      [&]<std::size_t... I>(std::index_sequence<I...>) {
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

      skip_hspace();
      if (p >= end) return false;
      if (*p == ',') {
        ++p;
        skip_hspace();
        continue;
      }
      if (*p == '}') {
        ++p;
        return (seen & required_mask) == required_mask;
      }
      return false;
    }
  }

  template <class Obj>
  auto parse_root(Obj& obj) -> bool {
    auto tup = ::hosq::detail::as_tuple(obj);
    constexpr std::size_t kCount = std::tuple_size_v<decltype(tup)>;
    constexpr std::uint64_t required_mask = [&]<std::size_t... I>(
                                                std::index_sequence<I...>) {
      std::uint64_t m = 0;
      ((m |=
        (::hosq::detail::IsOmitAbsentField<
             std::remove_cvref_t<std::tuple_element_t<I, decltype(tup)>>>::value
             ? std::uint64_t{0}
             : (std::uint64_t{1} << I))),
       ...);
      return m;
    }(std::make_index_sequence<kCount>{});

    std::uint64_t seen = 0;
    for (;;) {
      if (!skip_ws_and_comments()) return false;
      if (p == end) break;
      if (*p == '[') return false;  // Table header: fall back to full parser.
      std::string_view ksv;
      if (!scan_key(ksv)) return false;
      skip_hspace();
      if (p >= end || *p != '=') return false;
      ++p;
      skip_hspace();

      bool matched = false;
      bool field_ok = false;
      [&]<std::size_t... I>(std::index_sequence<I...>) {
        auto try_one = [&]<std::size_t Idx>() -> bool {
          auto& entry = std::get<Idx>(tup);
          using Raw = std::remove_cvref_t<decltype(entry)>;
          if (ksv != Raw::key_literal.view()) return false;
          matched = true;
          if ((seen & (std::uint64_t{1} << Idx)) != 0) return true;
          seen |= (std::uint64_t{1} << Idx);
          using ValElem = typename Raw::value_type;
          field_ok =
              parse_elem_storage<typename ValElem::decoder_type>(*entry, 1);
          return true;
        };
        (void)(try_one.template operator()<I>() || ...);
      }(std::make_index_sequence<kCount>{});
      if (!matched || !field_ok) return false;
      if (!skip_line_end()) return false;
    }
    return (seen & required_mask) == required_mask;
  }
};

}  // namespace toml_direct_detail

template <std::size_t N>
template <class T>
auto EntryInput<toml::Reader<N>>::try_decode_document(
    Reader&, typename Reader::state_type&, std::string_view in, T& out) const
    -> bool {
  if constexpr (toml_flat_schema<T>() ||
                !toml_direct_detail::IsDirectObject<T>::value) {
    return false;
  } else {
    toml_direct_detail::DirectParser<N> parser{in.data(), in.data() + in.size()};
    if (parser.parse_root(out)) return true;
    out = T{};
    return false;
  }
}

}  // namespace hosq::ext
