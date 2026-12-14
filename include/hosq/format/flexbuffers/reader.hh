#pragma once

#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "hosq/bytes_view.hh"
#include "hosq/context.hh"
#include "hosq/detail/byte_data.hh"
#include "hosq/detail/conversion/utf8.hh"
#include "hosq/detail/document_storage.hh"
#include "hosq/detail/frame_stack.hh"
#include "hosq/entry.hh"
#include "hosq/error.hh"
#include "hosq/format/detail/map_reader_option.hh"
#include "hosq/frame_storage.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/detail/typed_pipeline_traits.hh"
#include "hosq/pipeline/dom.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/typed_decode.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/token.hh"
#include "hosq/value_types.hh"
#include "hosq/view.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::flexbuffers {

using ReaderOptions = ::hosq::detail::option::BinaryOptions;
using ::hosq::detail::option::check_duplication;
using ::hosq::detail::option::check_utf8;
using ::hosq::detail::option::disable;
using ::hosq::detail::option::enable;
using ::hosq::detail::option::frames;
using ::hosq::detail::option::max_depth;

namespace reader_impl {

// FlatBuffers FlexBuffers wire-compatible reader. Traverses maps, vectors,
// typed vectors, strings, blobs, and inline/indirect scalars directly from the
// caller's buffer with O(1) container skipping and fast map projection.
/// Not thread-safe. Use a separate reader and state per thread.
template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
class Reader
    : public ReaderBase<Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>> {
  using C = ::hosq::detail::NativeContext;

 public:
  static constexpr ReaderOptions options{.check_duplication = CheckKeys,
                                         .max_depth = MaxDepth,
                                         .frames = Storage,
                                         .check_utf8 = CheckUtf8};
  static constexpr bool zero_allocation_reader = Storage == FrameStorage::fixed;

  using input_type = std::string_view;
  using Scalar =
      std::variant<std::monostate, std::int64_t, std::uint64_t, double, bool>;

  struct Frame {
    TokenType end = TokenType::ObjectEnd;
    std::size_t data_pos = 0;
    std::size_t elem_width = 1;
    std::size_t len = 0;
    std::size_t index = 0;
    std::size_t keys_pos = 0;
    std::size_t keys_width = 1;
    std::uint8_t fixed_type = 0;  // 0 = heterogeneous (types array follows)
    bool key_phase = true;
  };

  struct state_type {
    ::hosq::detail::DocumentStorage* document_storage{};
    using Frames = ::hosq::detail::FrameStack<Frame, MaxDepth, Storage>;
    std::string_view input;
    std::size_t pos = 0;
    bool started = false;
    Token token{.offset = 0, .length = 0, .type = TokenType::End, .context = 0};
    Scalar scalar;
    std::uint8_t binary_subtype = 0;
    std::uint8_t scalar_marker = 0;
    mutable ::hosq::detail::ErrorInfo failure = ::hosq::detail::ErrorInfo::ok();
    Frames flex_frames;

    struct Checkpoint {
      std::size_t pos{};
      bool started{};
      Frames flex_frames;
      Token token{};
      Scalar scalar;
    };

    auto checkpoint() const -> Checkpoint;

    void rollback(Checkpoint c);
  };

  void reset(state_type& s, input_type input) const;

  [[nodiscard]] auto current_token(const state_type& s) const -> const Token&;

  [[nodiscard]] auto input(const state_type& s) const -> BytesView;

  void report_error(const state_type& s, Error e) const;

  void clear_error(const state_type& s) const noexcept;

  [[nodiscard]] auto error(const state_type& s) const -> Error;

  auto read_semantic(const state_type& s, SemanticNumber& output) const -> bool;

  auto read_semantic(const state_type& s, bool& output) const -> bool;

  auto read_semantic(const state_type& s, std::nullptr_t&) const -> bool;

  auto read_string_source(const state_type& s, std::string_view& output) const
      -> bool;

  auto read_string(const state_type& s, std::string& output) const -> bool;

  auto read_bytes(const state_type& s, BytesValue& output) const -> bool;

  auto next_token_impl(state_type& s) const -> bool;

  static auto decode_ref(state_type& s, const unsigned char* base,
                         std::size_t size, std::size_t pos, std::size_t parent_w,
                         std::uint8_t packed) -> bool;

 private:
  static void report_error_info(const state_type& s,
                                ::hosq::detail::ErrorInfo error);

  static auto fail(state_type& s, ErrorCode code, std::string_view why) -> bool;
};

template <ReaderOptions Options = ReaderOptions{}>
using SelectedReader = Reader<Options.max_depth, Options.frames,
                              Options.check_duplication, Options.check_utf8>;

}  // namespace reader_impl

/// Enable check_duplication to reject repeated keys during DOM capture.
template <auto Config = ReaderOptions{},
          FrameStorage Storage = FrameStorage::dynamic>
using Reader = reader_impl::SelectedReader<
    ::hosq::detail::option::binary_options<Config, Storage>()>;

template <std::size_t MaxDepth>
using ZeroAllocReader = Reader<MaxDepth, FrameStorage::fixed>;

}  // namespace hosq::flexbuffers

namespace hosq {

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct ReaderTraits<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  using direct_collect_reader =
      flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>;
  static constexpr bool check_dom_keys = CheckKeys;
  static constexpr Format format = Format::flexbuffers;
  static constexpr bool is_binary_format = true;
};

namespace ext {

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct DecodeNumber<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  template <class T, class Context>
  auto operator()(const ScalarView&, const Context& ctx) const -> T;
};

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct DecodeBoolean<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx) const -> bool;
};

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct DecodeStringView<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx) const
      -> std::string_view;
};

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct DecodeSkipValue<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  using Reader =
      flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>;

  template <class T, TryPhase Phase>
  auto operator()(DecodeContext<T, Reader, Phase>& ctx) const -> void;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, DecodeContext<T, Reader, Phase>&) const
      -> void;

  template <class T, TryPhase Phase>
  auto operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx) const
      -> void;

  template <class T, TryPhase Phase>
  auto operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx) const
      -> void;
};

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  using Reader =
      flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>;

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

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct EntryInput<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  using Reader =
      flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>;
  using State = typename Reader::state_type;

  template <class Value>
  static HOSQ_ALWAYS_INLINE auto try_decode_local(
      Value& value, const unsigned char* base, std::size_t size, std::size_t pos,
      std::size_t parent_w, std::uint8_t packed, std::size_t depth,
      ::hosq::detail::DocumentStorage* storage) -> bool;

  template <bool SkipUnknown = true, class... Entries>
  auto decode_projection_members(
      std::tuple<Entries&...>& entries, Reader& reader, State& s,
      ::hosq::detail::MemberBits<sizeof...(Entries)>& seen) const -> bool;

  template <class... Entries, class Fallback>
  auto decode_ordered_entries(std::tuple<Entries&...>& entries, Reader&,
                              State& s, Fallback& fallback,
                              std::size_t* prefix = nullptr) const -> bool;
};

}  // namespace ext

static_assert(ReaderConcept<flexbuffers::Reader<>>);

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
struct ReaderErrorAccess<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>> {
  template <class State>
  static auto get(const flexbuffers::reader_impl::Reader<N, StorageMode,
                                                         CheckKeys, CheckUtf8>&,
                  const State& state) -> ErrorState {
    return {state.failure.code};
  }

  template <class State>
  static void report(const flexbuffers::reader_impl::Reader<
                         N, StorageMode, CheckKeys, CheckUtf8>&,
                     const State& state, ErrorInfo error) {
    if (state.failure.is_ok()) state.failure = error;
  }
};

}  // namespace hosq::detail

namespace hosq::flexbuffers::reader_impl {

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::current_token(
    const state_type& s) const -> const Token& {
  return s.token;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::input(
    const state_type& s) const -> BytesView {
  return BytesView::from_string_view(s.input);
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
void Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::report_error(
    const state_type& s, Error e) const {
  if (s.failure.is_ok()) s.failure = e;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
void Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::clear_error(
    const state_type& s) const noexcept {
  s.failure = ::hosq::detail::ErrorInfo::ok();
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::error(
    const state_type& s) const -> Error {
  return static_cast<Error>(s.failure);
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::read_semantic(
    const state_type& s, SemanticNumber& output) const -> bool {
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

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::read_semantic(
    const state_type& s, bool& output) const -> bool {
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

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::read_semantic(
    const state_type& s, std::nullptr_t&) const -> bool {
  if (s.failure) return false;
  if (s.token.type == TokenType::Scalar &&
      s.token.context ==
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::null))
    return true;
  report_error_info(s,
                    {ErrorCode::type_mismatch, s.token.offset, "expected null"});
  return false;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::read_string_source(
    const state_type& s, std::string_view& output) const -> bool {
  output = {};
  if (s.failure) return false;
  if (s.token.type != TokenType::Scalar ||
      s.token.context !=
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::string)) {
    report_error_info(
        s, {ErrorCode::type_mismatch, s.token.offset, "expected string"});
    return false;
  }
  output = s.input.substr(s.token.offset, s.token.length);
  return true;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::read_string(
    const state_type& s, std::string& output) const -> bool {
  output.clear();
  if (s.failure) return false;
  if (s.token.type != TokenType::Scalar ||
      s.token.context !=
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::string)) {
    report_error_info(
        s, {ErrorCode::type_mismatch, s.token.offset, "expected string"});
    return false;
  }
  const auto text = s.input.substr(s.token.offset, s.token.length);
  const auto invalid =
      CheckUtf8 ? ::hosq::detail::invalid_utf8_offset(text) : text.size();
  if (invalid != text.size()) {
    report_error_info(s, {ErrorCode::invalid_utf8, s.token.offset + invalid,
                          "invalid string UTF-8"});
    return false;
  }
  output = text;
  return true;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::read_bytes(
    const state_type& s, BytesValue& output) const -> bool {
  output = {};
  if (s.failure) return false;
  if (s.token.type != TokenType::Scalar ||
      s.token.context !=
          static_cast<std::uint8_t>(::hosq::detail::NativeContext::binary)) {
    report_error_info(
        s, {ErrorCode::type_mismatch, s.token.offset, "expected binary value"});
    return false;
  }
  const auto payload = s.input.substr(s.token.offset, s.token.length);
  output.value.reserve(payload.size());
  for (unsigned char byte : payload)
    output.value.push_back(static_cast<std::byte>(byte));
  output.subtype = s.binary_subtype;
  return true;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
void Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::report_error_info(
    const state_type& s, ::hosq::detail::ErrorInfo error) {
  if (s.failure.is_ok()) s.failure = error;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::fail(state_type& s,
                                                           ErrorCode code,
                                                           std::string_view why)
    -> bool {
  if (s.failure.is_ok()) s.failure = ::hosq::detail::ErrorInfo{code, s.pos, why};
  s.token = {s.pos, 0, TokenType::Error, 0};
  return false;
}

}  // namespace hosq::flexbuffers::reader_impl

namespace hosq::ext {

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, class Context>
auto DecodeNumber<flexbuffers::reader_impl::Reader<
    N, StorageMode, CheckKeys, CheckUtf8>>::operator()(const ScalarView&,
                                                       const Context& ctx) const
    -> T {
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

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class Context>
auto DecodeBoolean<flexbuffers::reader_impl::Reader<
    N, StorageMode, CheckKeys, CheckUtf8>>::operator()(const ScalarView&,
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

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class Context>
auto DecodeStringView<flexbuffers::reader_impl::Reader<
    N, StorageMode, CheckKeys, CheckUtf8>>::operator()(const ScalarView&,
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

namespace hosq::flexbuffers::detail {

inline auto load_le_u(const unsigned char* p, std::size_t w) noexcept
    -> std::uint64_t {
  if constexpr (std::endian::native == std::endian::little) {
    if (w == 1) return *p;
    if (w == 2) {
      std::uint16_t v{};
      std::memcpy(&v, p, 2);
      return v;
    }
    if (w == 4) {
      std::uint32_t v{};
      std::memcpy(&v, p, 4);
      return v;
    }
    if (w == 8) {
      std::uint64_t v{};
      std::memcpy(&v, p, 8);
      return v;
    }
  }
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < w; ++i)
    v |= static_cast<std::uint64_t>(p[i]) << (8 * i);
  return v;
}

inline auto load_le_i(const unsigned char* p, std::size_t w) noexcept
    -> std::int64_t {
  if constexpr (std::endian::native == std::endian::little) {
    const auto load = [&]<class I>() -> std::int64_t {
      I v{};
      std::memcpy(&v, p, sizeof(v));
      return v;
    };
    switch (w) {
      case 1:
        return load.template operator()<std::int8_t>();
      case 2:
        return load.template operator()<std::int16_t>();
      case 4:
        return load.template operator()<std::int32_t>();
      case 8:
        return load.template operator()<std::int64_t>();
      default:
        break;
    }
  }
  std::uint64_t u = load_le_u(p, w);
  if (w < 8 && (u & (std::uint64_t{1} << (w * 8 - 1))))
    u |= ~std::uint64_t{0} << (w * 8);
  return std::bit_cast<std::int64_t>(u);
}

inline auto load_le_f(const unsigned char* p, std::size_t w) noexcept -> double {
  if (w == 4) {
    const auto u = static_cast<std::uint32_t>(load_le_u(p, 4));
    return static_cast<double>(std::bit_cast<float>(u));
  }
  return std::bit_cast<double>(load_le_u(p, 8));
}

inline auto indirect(const unsigned char* base, std::size_t pos,
                     std::size_t width, std::size_t size,
                     std::size_t& target) noexcept -> bool {
  if (pos > size || width > size - pos) return false;
  const std::uint64_t rel = load_le_u(base + pos, width);
  if (rel > pos) return false;
  target = pos - static_cast<std::size_t>(rel);
  return true;
}

inline auto cstring_view(const unsigned char* base, std::size_t pos,
                         std::size_t size, std::string_view& out) noexcept
    -> bool {
  if (pos >= size) return false;
  const auto* nul = static_cast<const unsigned char*>(
      std::memchr(base + pos, '\0', size - pos));
  if (!nul) return false;
  out = {::hosq::detail::char_data(base + pos),
         static_cast<std::size_t>(nul - (base + pos))};
  return true;
}

inline auto read_string_at(const unsigned char* base, std::size_t pos,
                           std::size_t parent_w, std::size_t child_w,
                           std::size_t size, std::string_view& out) noexcept
    -> bool {
  std::size_t str_pos = 0;
  if (!indirect(base, pos, parent_w, size, str_pos)) return false;
  if (str_pos < child_w) return false;
  const std::uint64_t len = load_le_u(base + str_pos - child_w, child_w);
  if (len > size - str_pos) return false;
  out = {::hosq::detail::char_data(base + str_pos),
         static_cast<std::size_t>(len)};
  return true;
}

}  // namespace hosq::flexbuffers::detail

namespace hosq::flexbuffers::reader_impl {

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
inline auto
Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::state_type::checkpoint() const
    -> Checkpoint {
  return {pos, started, flex_frames, token, scalar};
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
inline void Reader<MaxDepth, Storage, CheckKeys,
                   CheckUtf8>::state_type::rollback(Checkpoint c) {
  pos = c.pos;
  started = c.started;
  flex_frames = std::move(c.flex_frames);
  token = c.token;
  scalar = c.scalar;
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
inline void Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::reset(
    state_type& s, input_type input) const {
  s = {};
  s.input = input;
  s.flex_frames.clear();
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
inline auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::next_token_impl(
    state_type& s) const -> bool {
  if (s.failure) return false;
  const auto* base = ::hosq::detail::byte_data(s.input.data());
  const std::size_t size = s.input.size();
  if (!s.started) {
    s.started = true;
    if (size < 3)
      return fail(s, ErrorCode::unexpected_eof,
                  "FlexBuffers buffer shorter than 3 bytes");
    const std::size_t root_w = base[size - 1];
    if (root_w != 1 && root_w != 2 && root_w != 4 && root_w != 8)
      return fail(s, ErrorCode::invalid_type_marker,
                  "invalid FlexBuffers root byte width");
    if (size < root_w + 2)
      return fail(s, ErrorCode::unexpected_eof,
                  "truncated FlexBuffers root value");
    const std::uint8_t packed = base[size - 2];
    const std::size_t root_pos = size - 2 - root_w;
    return decode_ref(s, base, size, root_pos, root_w, packed);
  }

  if (s.flex_frames.empty()) {
    s.token = {size, 0, TokenType::End, 0};
    s.scalar = {};
    return true;
  }

  auto& f = s.flex_frames.back();
  if (f.index >= f.len) {
    const auto end_tok = f.end;
    const auto pos = f.data_pos;
    s.flex_frames.pop_back();
    s.token = {pos, 0, end_tok, 0};
    s.scalar = {};
    return true;
  }

  if (f.end == TokenType::ObjectEnd && f.key_phase) {
    f.key_phase = false;
    std::size_t key_pos = 0;
    if (!detail::indirect(base, f.keys_pos + f.index * f.keys_width,
                          f.keys_width, size, key_pos))
      return fail(s, ErrorCode::invalid_length,
                  "invalid FlexBuffers map key offset");
    std::string_view ksv;
    if (!detail::cstring_view(base, key_pos, size, ksv))
      return fail(s, ErrorCode::unexpected_eof,
                  "unterminated FlexBuffers map key");
    s.token = {key_pos, ksv.size(), TokenType::Scalar,
               static_cast<std::uint8_t>(C::string)};
    s.scalar = {};
    return true;
  }

  const std::size_t idx = f.index++;
  if (f.end == TokenType::ObjectEnd) f.key_phase = true;
  const std::size_t elem_pos = f.data_pos + idx * f.elem_width;
  std::uint8_t packed = 0;
  if (f.fixed_type != 0) {
    packed = f.fixed_type;
  } else {
    const std::size_t type_pos = f.data_pos + f.len * f.elem_width + idx;
    if (type_pos >= size)
      return fail(s, ErrorCode::unexpected_eof,
                  "truncated FlexBuffers vector type table");
    packed = base[type_pos];
  }
  return decode_ref(s, base, size, elem_pos, f.elem_width, packed);
}

template <std::size_t MaxDepth, FrameStorage Storage, bool CheckKeys,
          bool CheckUtf8>
inline auto Reader<MaxDepth, Storage, CheckKeys, CheckUtf8>::decode_ref(
    state_type& s, const unsigned char* base, std::size_t size, std::size_t pos,
    std::size_t parent_w, std::uint8_t packed) -> bool {
  const unsigned ftype = packed >> 2;
  const std::size_t child_w = std::size_t{1} << (packed & 3u);
  if (pos > size || parent_w > size - pos)
    return fail(s, ErrorCode::unexpected_eof, "truncated FlexBuffers value");
  s.scalar = {};
  switch (ftype) {
    case 0:  // Null
      s.token = {pos, parent_w, TokenType::Scalar,
                 static_cast<std::uint8_t>(C::null)};
      return true;
    case 1:  // Int
      s.scalar = detail::load_le_i(base + pos, parent_w);
      s.token = {pos, parent_w, TokenType::Scalar,
                 static_cast<std::uint8_t>(C::number)};
      return true;
    case 2:  // UInt
      s.scalar = detail::load_le_u(base + pos, parent_w);
      s.token = {pos, parent_w, TokenType::Scalar,
                 static_cast<std::uint8_t>(C::number)};
      return true;
    case 3:  // Float
      if (parent_w != 4 && parent_w != 8)
        return fail(s, ErrorCode::invalid_type_marker,
                    "FlexBuffers float requires 4 or 8 byte width");
      s.scalar = detail::load_le_f(base + pos, parent_w);
      s.token = {pos, parent_w, TokenType::Scalar,
                 static_cast<std::uint8_t>(C::number)};
      return true;
    case 4: {  // Key
      std::size_t kpos = 0;
      std::string_view ksv;
      if (!detail::indirect(base, pos, parent_w, size, kpos) ||
          !detail::cstring_view(base, kpos, size, ksv))
        return fail(s, ErrorCode::invalid_length, "invalid FlexBuffers key");
      s.token = {kpos, ksv.size(), TokenType::Scalar,
                 static_cast<std::uint8_t>(C::string)};
      return true;
    }
    case 5: {  // String
      std::string_view sv;
      if (!detail::read_string_at(base, pos, parent_w, child_w, size, sv))
        return fail(s, ErrorCode::invalid_length, "invalid FlexBuffers string");
      const auto off =
          static_cast<std::size_t>(::hosq::detail::byte_data(sv.data()) - base);
      s.token = {off, sv.size(), TokenType::Scalar,
                 static_cast<std::uint8_t>(C::string)};
      return true;
    }
    case 6:  // IndirectInt
    case 7:  // IndirectUInt
    case 8:  // IndirectFloat
    {
      std::size_t target = 0;
      if (!detail::indirect(base, pos, parent_w, size, target) ||
          child_w > size - target)
        return fail(s, ErrorCode::invalid_length,
                    "invalid FlexBuffers indirect scalar");
      if (ftype == 6)
        s.scalar = detail::load_le_i(base + target, child_w);
      else if (ftype == 7)
        s.scalar = detail::load_le_u(base + target, child_w);
      else {
        if (child_w != 4 && child_w != 8)
          return fail(s, ErrorCode::invalid_type_marker,
                      "FlexBuffers indirect float requires 4 or 8 bytes");
        s.scalar = detail::load_le_f(base + target, child_w);
      }
      s.token = {target, child_w, TokenType::Scalar,
                 static_cast<std::uint8_t>(C::number)};
      return true;
    }
    case 9: {  // Map
      if (s.flex_frames.size() >= MaxDepth)
        return fail(s, ErrorCode::depth_limit_exceeded,
                    "FlexBuffers container depth");
      std::size_t mpos = 0;
      if (!detail::indirect(base, pos, parent_w, size, mpos) ||
          mpos < 3 * child_w)
        return fail(s, ErrorCode::invalid_length, "invalid FlexBuffers map");
      std::size_t kpos = 0;
      if (!detail::indirect(base, mpos - 3 * child_w, child_w, size, kpos))
        return fail(s, ErrorCode::invalid_length,
                    "invalid FlexBuffers map keys vector");
      const std::uint64_t kw =
          detail::load_le_u(base + mpos - 2 * child_w, child_w);
      if (kw != 1 && kw != 2 && kw != 4 && kw != 8)
        return fail(s, ErrorCode::invalid_type_marker,
                    "invalid FlexBuffers map key width");
      const std::uint64_t len =
          detail::load_le_u(base + mpos - child_w, child_w);
      if (len > (size - mpos) / (child_w + 1))
        return fail(s, ErrorCode::invalid_length,
                    "FlexBuffers map length exceeds buffer");
      s.flex_frames.push_back(Frame{
          .end = TokenType::ObjectEnd,
          .data_pos = mpos,
          .elem_width = child_w,
          .len = static_cast<std::size_t>(len),
          .index = 0,
          .keys_pos = kpos,
          .keys_width = static_cast<std::size_t>(kw),
          .fixed_type = 0,
          .key_phase = true,
      });
      s.token = {mpos, 0, TokenType::ObjectBegin, 0};
      return true;
    }
    case 10:  // Vector
    case 11:  // VectorInt
    case 12:  // VectorUInt
    case 13:  // VectorFloat
    case 14:  // VectorKey
    case 15:  // VectorString (deprecated)
    // Fixed-length typed vectors encode the length and scalar type in ftype.
    case 16:
    case 17:
    case 18:  // int2, uint2, float2
    case 19:
    case 20:
    case 21:  // int3, uint3, float3
    case 22:
    case 23:
    case 24:  // int4, uint4, float4
    case 36:  // VectorBool
    {
      if (s.flex_frames.size() >= MaxDepth)
        return fail(s, ErrorCode::depth_limit_exceeded,
                    "FlexBuffers container depth");
      std::size_t vpos = 0;
      const bool fixed_length = ftype >= 16 && ftype <= 24;
      if (!detail::indirect(base, pos, parent_w, size, vpos) ||
          (!fixed_length && vpos < child_w))
        return fail(s, ErrorCode::invalid_length, "invalid FlexBuffers vector");
      const std::uint64_t len =
          fixed_length ? 2 + (ftype - 16) / 3
                       : detail::load_le_u(base + vpos - child_w, child_w);
      const std::size_t per_elem = ftype == 10 ? (child_w + 1) : child_w;
      if (len > (size - vpos) / per_elem)
        return fail(s, ErrorCode::invalid_length,
                    "FlexBuffers vector length exceeds buffer");
      unsigned element_type = 0;
      if (fixed_length)
        element_type = 1 + (ftype - 16) % 3;
      else if (ftype == 15)
        element_type = 4;  // No string length width is stored. Read as keys.
      else if (ftype == 36)
        element_type = 26;
      else if (ftype != 10)
        element_type = ftype - 10;
      const auto fixed = static_cast<std::uint8_t>(
          element_type == 0 ? 0 : (element_type << 2) | (packed & 3u));
      s.flex_frames.push_back(Frame{
          .end = TokenType::ArrayEnd,
          .data_pos = vpos,
          .elem_width = child_w,
          .len = static_cast<std::size_t>(len),
          .index = 0,
          .keys_pos = 0,
          .keys_width = 1,
          .fixed_type = fixed,
          .key_phase = false,
      });
      s.token = {vpos, 0, TokenType::ArrayBegin, 0};
      return true;
    }
    case 25: {  // Blob
      std::size_t bpos = 0;
      if (!detail::indirect(base, pos, parent_w, size, bpos) || bpos < child_w)
        return fail(s, ErrorCode::invalid_length, "invalid FlexBuffers blob");
      const std::uint64_t len =
          detail::load_le_u(base + bpos - child_w, child_w);
      if (len > size - bpos)
        return fail(s, ErrorCode::invalid_length,
                    "FlexBuffers blob exceeds buffer");
      s.token = {bpos, static_cast<std::size_t>(len), TokenType::Scalar,
                 static_cast<std::uint8_t>(C::binary)};
      return true;
    }
    case 26:  // Bool
      s.scalar = detail::load_le_u(base + pos, parent_w) != 0;
      s.token = {pos, parent_w, TokenType::Scalar,
                 static_cast<std::uint8_t>(C::boolean)};
      return true;
    default:
      return fail(s, ErrorCode::invalid_type_marker,
                  "unsupported FlexBuffers type");
  }
}

}  // namespace hosq::flexbuffers::reader_impl

namespace hosq::ext {

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeSkipValue<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(DecodeContext<T, Reader, Phase>& ctx) const -> void {
  auto& reader = ctx.reader();
  auto& s = ctx.reader_state();
  if constexpr (Phase == TryPhase::normal) {
    if (!reader.next_token(s)) [[unlikely]]
      return;
  }
  if (s.token.type == TokenType::Scalar) return;
  if ((s.token.type == TokenType::ObjectBegin ||
       s.token.type == TokenType::ArrayBegin) &&
      !s.flex_frames.empty()) {
    const auto f = s.flex_frames.back();
    s.flex_frames.pop_back();
    s.token = {f.data_pos, 0, f.end, 0};
    s.scalar = {};
    return;
  }
  ::hosq::detail::report_reader_error(
      reader, s,
      {ErrorCode::type_mismatch, s.token.offset,
       "FlexBuffers decode::skip expected scalar, array, or object"});
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeSkipValue<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ScalarView&, DecodeContext<T, Reader, Phase>&) const -> void {}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeSkipValue<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx) const
    -> void {
  (*this)(ctx);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeSkipValue<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx) const
    -> void {
  (*this)(ctx);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class Value>
HOSQ_ALWAYS_INLINE auto EntryInput<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
    try_decode_local(Value& value, const unsigned char* base, std::size_t size,
                     std::size_t pos, std::size_t parent_w, std::uint8_t packed,
                     std::size_t depth, ::hosq::detail::DocumentStorage* storage)
        -> bool {
  using Dec = typename Value::decoder_type;
  using Storage = typename Value::storage_type;
  const unsigned ftype = packed >> 2;
  const std::size_t child_w = std::size_t{1} << (packed & 3u);
  auto read_int = [&](auto& out) -> bool {
    using IntT = std::remove_cvref_t<decltype(out)>;
    if (ftype == 1) {
      const auto v = flexbuffers::detail::load_le_i(base + pos, parent_w);
      if (!std::in_range<IntT>(v)) return false;
      out = static_cast<IntT>(v);
      return true;
    }
    if (ftype == 2) {
      const auto v = flexbuffers::detail::load_le_u(base + pos, parent_w);
      if (!std::in_range<IntT>(v)) return false;
      out = static_cast<IntT>(v);
      return true;
    }
    return false;
  };
  auto read_double = [&](double& out) -> bool {
    if (ftype == 3 && (parent_w == 4 || parent_w == 8)) {
      out = flexbuffers::detail::load_le_f(base + pos, parent_w);
      return true;
    }
    return false;
  };

  if constexpr (::hosq::detail::document_text<Dec>) {
    std::string_view sv;
    if (!storage ||
        !(ftype == 5 && flexbuffers::detail::read_string_at(
                            base, pos, parent_w, child_w, size, sv)) ||
        (CheckUtf8 && !::hosq::detail::valid_binary_owned_utf8(sv)))
      return false;
    value.value() = sv;
    return true;
  } else if constexpr (::hosq::detail::BinaryOwnedStringPipeline<Dec>::value) {
    if (ftype != 5) return false;
    std::string_view sv;
    if (!flexbuffers::detail::read_string_at(base, pos, parent_w, child_w, size,
                                             sv))
      return false;
    if constexpr (::hosq::detail::BinaryOwnedStringPipeline<Dec>::is_once) {
      return ::hosq::detail::read_new_binary_owned_string<CheckUtf8>(
          value.value(), sv);
    } else {
      if (CheckUtf8 && ::hosq::detail::invalid_utf8_offset(sv) != sv.size())
        return false;
      value.value().assign(sv.data(), sv.size());
      return true;
    }
  } else if constexpr (::hosq::detail::DocumentArray<Dec>::value ||
                       ::hosq::detail::TypedNumArrayPipelineInfo<Dec>::value) {
    constexpr bool view = ::hosq::detail::DocumentArray<Dec>::value;
    if constexpr (view)
      if (!storage) return false;
    using ArrayInfo =
        std::conditional_t<view, ::hosq::detail::DocumentArray<Dec>,
                           ::hosq::detail::TypedNumArrayPipelineInfo<Dec>>;
    using ElemT = typename ArrayInfo::elem_type;
    constexpr bool is_float = ArrayInfo::floating;
    if (depth >= N) return false;
    const bool fixed_length = ftype >= 16 && ftype <= 24;
    const bool is_vec =
        ftype == 10 || (ftype >= 11 && ftype <= 13) || fixed_length;
    if (!is_vec) return false;
    std::size_t vpos = 0;
    if (!flexbuffers::detail::indirect(base, pos, parent_w, size, vpos) ||
        (!fixed_length && vpos < child_w))
      return false;
    const std::uint64_t len = fixed_length ? 2 + (ftype - 16) / 3
                                           : flexbuffers::detail::load_le_u(
                                                 base + vpos - child_w, child_w);
    const std::size_t per_elem = ftype == 10 ? (child_w + 1) : child_w;
    if (len > (size - vpos) / per_elem) return false;
    std::vector<ElemT> vec;
    vec.reserve(static_cast<std::size_t>(len));
    if (ftype == 10) {
      const std::size_t tbase = vpos + static_cast<std::size_t>(len) * child_w;
      std::size_t i = 0;
      if constexpr (!is_float && std::signed_integral<ElemT> &&
                    std::endian::native == std::endian::little) {
        if (len >= 4 && child_w <= sizeof(ElemT)) {
          // Check four tags while consuming their four values. If the
          // group is mixed, continue the general decoder at this group.
          // No values already written to the destination are read again.
          vec.resize(static_cast<std::size_t>(len));
          const auto convert = [&]<class Source>() -> auto {
            for (; len - i >= 4; i += 4) {
              std::uint32_t tags{};
              std::memcpy(&tags, base + tbase + i, sizeof(tags));
              if ((tags & 0xfcfcfcfcU) != 0x04040404U) break;
              const auto* src = base + vpos + i * sizeof(Source);
              if constexpr (std::same_as<Source, ElemT>) {
                std::memcpy(vec.data() + i, src, 4 * sizeof(Source));
              } else {
                for (std::size_t j = 0; j < 4; ++j) {
                  Source v{};
                  std::memcpy(&v, src + j * sizeof(Source), sizeof(Source));
                  vec[i + j] = static_cast<ElemT>(+v);
                }
              }
            }
          };
          switch (child_w) {
            case 1:
              convert.template operator()<std::int8_t>();
              break;
            case 2:
              convert.template operator()<std::int16_t>();
              break;
            case 4:
              convert.template operator()<std::int32_t>();
              break;
            case 8:
              convert.template operator()<std::int64_t>();
              break;
            default:
              break;
          }
          vec.resize(i);
        }
      }
      for (; i < len; ++i) {
        const unsigned ef = base[tbase + i] >> 2;
        const unsigned char* ep = base + vpos + i * child_w;
        if constexpr (is_float) {
          if constexpr (std::same_as<ElemT, double>) {
            if (ef != 3 || (child_w != 4 && child_w != 8)) return false;
            vec.push_back(flexbuffers::detail::load_le_f(ep, child_w));
          } else {
            return false;
          }
        } else {
          if (ef == 1) {
            const auto v = flexbuffers::detail::load_le_i(ep, child_w);
            if (!std::in_range<ElemT>(v)) return false;
            vec.push_back(static_cast<ElemT>(v));
          } else if (ef == 2) {
            const auto v = flexbuffers::detail::load_le_u(ep, child_w);
            if (!std::in_range<ElemT>(v)) return false;
            vec.push_back(static_cast<ElemT>(v));
          } else {
            return false;
          }
        }
      }
    } else {
      const unsigned ef = fixed_length ? (1 + (ftype - 16) % 3) : (ftype - 10);
      if constexpr (is_float) {
        if constexpr (std::same_as<ElemT, double>) {
          if (ef != 3 || (child_w != 4 && child_w != 8)) return false;
          for (std::size_t i = 0; i < len; ++i) {
            vec.push_back(flexbuffers::detail::load_le_f(
                base + vpos + i * child_w, child_w));
          }
        } else {
          return false;
        }
      } else {
        if (ef == 1) {
          for (std::size_t i = 0; i < len; ++i) {
            const auto v = flexbuffers::detail::load_le_i(
                base + vpos + i * child_w, child_w);
            if (!std::in_range<ElemT>(v)) return false;
            vec.push_back(static_cast<ElemT>(v));
          }
        } else if (ef == 2) {
          for (std::size_t i = 0; i < len; ++i) {
            const auto v = flexbuffers::detail::load_le_u(
                base + vpos + i * child_w, child_w);
            if (!std::in_range<ElemT>(v)) return false;
            vec.push_back(static_cast<ElemT>(v));
          }
        } else {
          return false;
        }
      }
    }
    if constexpr (view)
      value.value() = storage->keep(std::move(vec));
    else
      value.value() = std::move(vec);
    return true;
  }

  if constexpr (decode::detail::Number<Storage>) {
    if constexpr (std::same_as<Dec,
                               Pipeline<scan::detail::ScanScalar{},
                                        decode::detail::NumberImpl<Storage>{},
                                        store::detail::AssignImpl{}>>) {
      if constexpr (std::integral<Storage> && !std::same_as<Storage, bool>) {
        Storage v{};
        if (!read_int(v)) return false;
        value.value() = v;
        return true;
      } else if constexpr (std::same_as<Storage, double>) {
        double v{};
        if (!read_double(v)) return false;
        value.value() = v;
        return true;
      }
    }
  }
  if constexpr (std::same_as<Dec, Pipeline<scan::detail::ScanScalar{},
                                           decode::detail::StringViewImpl{},
                                           store::detail::AssignImpl{}>>) {
    if (ftype != 5) return false;
    std::string_view sv;
    if (!flexbuffers::detail::read_string_at(base, pos, parent_w, child_w, size,
                                             sv))
      return false;
    value.value() = sv;
    return true;
  } else if constexpr (std::same_as<Dec,
                                    Pipeline<scan::detail::ScanScalar{},
                                             decode::detail::BooleanImpl{},
                                             store::detail::AssignImpl{}>>) {
    if (ftype != 26) return false;
    value.value() = flexbuffers::detail::load_le_u(base + pos, parent_w) != 0;
    return true;
  } else {
    using Inner = Storage;
    if constexpr (std::integral<Inner> && !std::same_as<Inner, bool>) {
      if constexpr (std::same_as<
                        Dec,
                        Pipeline<scan::detail::ScanScalar{},
                                 decode::detail::TypedNumberImpl<Inner, false>{},
                                 store::detail::OnceImpl{}>>) {
        Inner v{};
        if (!read_int(v)) return false;

        value.value() = v;
        return true;
      }
    }
    if constexpr (std::same_as<
                      Dec,
                      Pipeline<scan::detail::ScanScalar{},
                               decode::detail::TypedNumberImpl<double, true>{},
                               store::detail::OnceImpl{}>>) {
      double v{};
      if (!read_double(v)) return false;

      value.value() = v;
      return true;
    } else if constexpr (std::same_as<
                             Dec, Pipeline<scan::detail::ScanScalar{},
                                           decode::detail::TypedBooleanImpl{},
                                           store::detail::OnceImpl{}>>) {
      if (ftype != 26) return false;

      value.value() = flexbuffers::detail::load_le_u(base + pos, parent_w) != 0;
      return true;
    } else if constexpr (std::same_as<Dec,
                                      Pipeline<scan::detail::ScanScalar{},
                                               decode::detail::ScalarCodecImpl<
                                                   std::nullptr_t>{},
                                               store::detail::OnceImpl{}>>) {
      if (ftype != 0) return false;

      value.value() = nullptr;
      return true;
    }
  }
  return false;
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <bool SkipUnknown, class... Entries>
auto EntryInput<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
    decode_projection_members(
        std::tuple<Entries&...>& entries, Reader& reader, State& s,
        ::hosq::detail::MemberBits<sizeof...(Entries)>& seen) const -> bool {
  if (s.failure || s.flex_frames.empty() ||
      s.flex_frames.back().end != TokenType::ObjectEnd ||
      !s.flex_frames.back().key_phase)
    return false;
  const auto* base = ::hosq::detail::byte_data(s.input.data());
  const std::size_t size = s.input.size();
  const auto frame = s.flex_frames.back();
  std::size_t idx = frame.index;
  std::size_t elem_pos = 0;
  std::uint8_t packed = 0;
  bool ok = true;

  auto handlers = [&]<std::size_t... I>(std::index_sequence<I...>) -> auto {
    return std::tuple{meta::make_handler<
        std::remove_cvref_t<Entries>::key_literal>([&]() -> void {
      if (seen[I]) {
        ok = false;
        return;
      }
      auto& item = std::get<I>(entries);
      auto& val = ::hosq::detail::EntryAccess::value_elem(item);
      using Value = std::remove_cvref_t<decltype(val)>;
      using Ctx =
          DecodeContext<typename Value::storage_type, Reader, TryPhase::first>;
      if constexpr (std::is_void_v<decltype(val.decode(std::declval<Ctx&>()))>) {
        if (try_decode_local(val, base, size, elem_pos, frame.elem_width, packed,
                             s.flex_frames.size(), s.document_storage)) {
          seen.set(I);
          return;
        }
        s.flex_frames.back().index = idx + 1;
        s.flex_frames.back().key_phase = true;
        if (!Reader::decode_ref(s, base, size, elem_pos, frame.elem_width,
                                packed)) {
          ok = false;
          return;
        }
        if constexpr (std::is_void_v<typename Value::storage_type>) {
          Ctx ctx{reader, s};
          val.decode(ctx);
        } else {
          Ctx ctx{val.value(), reader, s};
          val.decode(ctx);
        }
        if (s.failure)
          ok = false;
        else
          seen.set(I);
        return;
      }
      ok = false;
    })...};
  }(std::index_sequence_for<Entries...>{});

  const std::size_t types_base = frame.data_pos + frame.len * frame.elem_width;
  while (idx < frame.len) {
    std::size_t key_pos = 0;
    std::string_view key;
    if (!flexbuffers::detail::indirect(base,
                                       frame.keys_pos + idx * frame.keys_width,
                                       frame.keys_width, size, key_pos) ||
        !flexbuffers::detail::cstring_view(base, key_pos, size, key)) {
      s.flex_frames.back().index = idx;
      return false;
    }
    elem_pos = frame.data_pos + idx * frame.elem_width;
    packed = base[types_base + idx];
    if (meta::match(key, handlers)) {
      if (!ok) {
        if (!s.failure) s.flex_frames.back().index = idx;
        return false;
      }
    } else if constexpr (!SkipUnknown) {
      s.flex_frames.back().index = idx;
      return false;
    }
    ++idx;
  }
  s.flex_frames.pop_back();
  s.token = {frame.data_pos, 0, TokenType::ObjectEnd, 0};
  s.scalar = {};
  return true;
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class... Entries, class Fallback>
auto EntryInput<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
    decode_ordered_entries(std::tuple<Entries&...>& entries, Reader&, State& s,
                           Fallback& fallback, std::size_t* prefix) const
    -> bool {
  if (s.failure || s.flex_frames.empty() ||
      s.flex_frames.back().end != TokenType::ObjectEnd ||
      !s.flex_frames.back().key_phase)
    return false;
  const auto* base = ::hosq::detail::byte_data(s.input.data());
  const std::size_t size = s.input.size();
  const auto frame = s.flex_frames.back();
  const std::size_t types_base = frame.data_pos + frame.len * frame.elem_width;
  const std::size_t depth = s.flex_frames.size();
  std::size_t idx = frame.index;
  bool ok = true;

  auto step_entry = [&]<class Entry>(Entry& entry) -> bool {
    using RawEntry = std::remove_cvref_t<Entry>;
    if constexpr (::hosq::detail::ConstKeyEntryT<RawEntry>) {
      if (idx < frame.len) {
        constexpr auto key = RawEntry::key_literal.view();
        constexpr std::size_t key_zlen = key.size() + 1;
        std::size_t key_pos = 0;
        if (flexbuffers::detail::indirect(
                base, frame.keys_pos + idx * frame.keys_width, frame.keys_width,
                size, key_pos) &&
            size - key_pos >= key_zlen &&
            std::memcmp(base + key_pos, RawEntry::key_literal.data(),
                        key_zlen) == 0) {
          const std::size_t elem_pos = frame.data_pos + idx * frame.elem_width;
          const std::uint8_t packed = base[types_base + idx];
          auto& val = ::hosq::detail::EntryAccess::value_elem(entry);
          if (try_decode_local(val, base, size, elem_pos, frame.elem_width,
                               packed, depth, s.document_storage)) {
            ++idx;
            if (prefix) ++*prefix;
            return true;
          }
        }
      }
    }
    s.flex_frames.back().index = idx;
    s.flex_frames.back().key_phase = true;
    if (!fallback(entry) || s.failure) {
      ok = false;
      return false;
    }
    idx = s.flex_frames.back().index;
    return true;
  };

  (void)std::apply(
      [&](auto&... entry) -> bool { return (step_entry(entry) && ...); },
      entries);
  if (!ok) return false;
  if (idx == frame.len) {
    s.flex_frames.pop_back();
    s.token = {frame.data_pos, 0, TokenType::ObjectEnd, 0};
    s.scalar = {};
    return true;
  }
  s.flex_frames.back().index = idx;
  s.flex_frames.back().key_phase = true;
  return false;
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ObjectView&, DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ArrayView&, DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ScalarView&, DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(const ScalarView&, const DecodeContext<T, Reader, Phase>& ctx,
           std::size_t max_depth) const -> Dom {
  auto& reader = const_cast<Reader&>(ctx.reader());
  auto& s = const_cast<typename Reader::state_type&>(ctx.reader_state());
  return capture(reader, s, max_depth);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
template <class T, TryPhase Phase>
auto DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
operator()(DecodeContext<T, Reader, Phase>& ctx, std::size_t max_depth) const
    -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <std::size_t N, FrameStorage StorageMode, bool CheckKeys,
          bool CheckUtf8>
auto DecodeDom<
    flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>::
    capture(Reader& reader, typename Reader::state_type& s,
            std::size_t max_depth) -> Dom {
  if (s.failure) return {};

  using Keys = ::hosq::detail::CaptureKeys<
      flexbuffers::reader_impl::Reader<N, StorageMode, CheckKeys, CheckUtf8>>;
  auto fallback = [&]() -> Dom {
    ::hosq::detail::DomData data;
    std::string scratch;
    if (!::hosq::detail::append_dom_value<Keys>(data, reader, s, 0, max_depth,
                                                scratch))
      return {};
    return ::hosq::detail::DomInternalAccess::make(std::move(data));
  };

  const bool is_obj = s.token.type == TokenType::ObjectBegin;
  const bool is_arr = s.token.type == TokenType::ArrayBegin;
  if ((!is_obj && !is_arr) || s.flex_frames.empty() || max_depth == 0)
    return fallback();

  const auto& root_frame = s.flex_frames.back();
  if (root_frame.index != 0) return fallback();

  const std::size_t eff_max_depth = std::min(
      max_depth,
      N >= s.flex_frames.size() ? N - s.flex_frames.size() + 1 : std::size_t{0});
  if (eff_max_depth == 0) return fallback();

  const auto* base = ::hosq::detail::byte_data(s.input.data());
  const std::size_t size = s.input.size();

  ::hosq::detail::DomData data;
  ::hosq::detail::prepare_dom_capture(data, s, true);
  if (size >= 64) {
    data.nodes.reserve(size / 6 + 16);
    if (data.wire.external.empty()) data.arena.reserve(size);
  }

  auto push_leaf = [&](DomKind kind, std::uint8_t aux, std::uint32_t count,
                       std::uint64_t payload) -> auto {
    const auto next = static_cast<std::uint32_t>(data.nodes.size() + 1);
    data.nodes.push_back(
        ::hosq::detail::DomNode::leaf(kind, aux, next, count, payload));
  };

  auto push_valid_str = [&](std::string_view sv) -> bool {
    if (CheckUtf8 && !::hosq::detail::valid_binary_owned_utf8(sv)) return false;
    const auto off = ::hosq::detail::capture_slice(data, sv.data(), sv.size());
    push_leaf(DomKind::String, 0, static_cast<std::uint32_t>(sv.size()), off);
    return true;
  };

  // A signed byte <= 0 is either the terminator or non-ASCII. Only
  // publish a key if the first such byte is NUL. Otherwise use the full
  // bounded string and UTF-8 checks below.
  auto push_key = [&](std::size_t pos) HOSQ_ALWAYS_INLINE_ATTR -> bool {
    if constexpr (std::endian::native == std::endian::little) {
      constexpr std::size_t width = 16;
      if (pos <= size && size - pos >= width) {
        const auto* p = base + pos;
        std::uint64_t a = 0, b = 0;
        std::memcpy(&a, p, 8);
        std::memcpy(&b, p + 8, 8);
        constexpr auto hi = 0x8080808080808080ULL;
        constexpr auto one = 0x0101010101010101ULL;
        const auto left = ((a - one) | a) & hi;
        const auto right = ((b - one) | b) & hi;
        const auto mask = left ? left : right;
        if (mask) {
          const auto n =
              static_cast<unsigned>(std::countr_zero(mask)) / 8 + (left ? 0 : 8);
          if (p[n] == 0) {
            const auto off = ::hosq::detail::capture_slice(
                data, ::hosq::detail::char_data(p), n);
            push_leaf(DomKind::String, 0, n, off);
            return true;
          }
        }
      }
    }
    std::string_view ksv;
    return flexbuffers::detail::cstring_view(base, pos, size, ksv) &&
           push_valid_str(ksv);
  };
  auto decode_value = [&](auto&& self, std::size_t pos, std::size_t parent_w,
                          std::uint8_t packed, std::size_t depth) -> bool {
    const unsigned ftype = packed >> 2;
    const std::size_t child_w = std::size_t{1} << (packed & 3u);
    if (pos > size || parent_w > size - pos) return false;
    switch (ftype) {
      case 0:
        push_leaf(DomKind::Null, 0, 0, 0);
        return true;
      case 1: {
        const auto v = flexbuffers::detail::load_le_i(base + pos, parent_w);
        push_leaf(DomKind::Int64, 0, 0, std::bit_cast<std::uint64_t>(v));
        return true;
      }
      case 2: {
        const auto v = flexbuffers::detail::load_le_u(base + pos, parent_w);
        const auto kind = v <= static_cast<std::uint64_t>(
                                   std::numeric_limits<std::int64_t>::max())
                              ? DomKind::Int64
                              : DomKind::Uint64;
        push_leaf(kind, 0, 0, v);
        return true;
      }
      case 3: {
        if (parent_w != 4 && parent_w != 8) return false;
        const double d = flexbuffers::detail::load_le_f(base + pos, parent_w);
        push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
        return true;
      }
      case 4: {
        std::size_t kpos = 0;
        std::string_view ksv;
        if (!flexbuffers::detail::indirect(base, pos, parent_w, size, kpos) ||
            !flexbuffers::detail::cstring_view(base, kpos, size, ksv))
          return false;
        return push_valid_str(ksv);
      }
      case 5: {
        std::string_view sv;
        if (!flexbuffers::detail::read_string_at(base, pos, parent_w, child_w,
                                                 size, sv))
          return false;
        return push_valid_str(sv);
      }
      case 6:
      case 7:
      case 8: {
        std::size_t target = 0;
        if (!flexbuffers::detail::indirect(base, pos, parent_w, size, target) ||
            child_w > size - target)
          return false;
        if (ftype == 6) {
          const auto v = flexbuffers::detail::load_le_i(base + target, child_w);
          push_leaf(DomKind::Int64, 0, 0, std::bit_cast<std::uint64_t>(v));
        } else if (ftype == 7) {
          const auto v = flexbuffers::detail::load_le_u(base + target, child_w);
          const auto kind = v <= static_cast<std::uint64_t>(
                                     std::numeric_limits<std::int64_t>::max())
                                ? DomKind::Int64
                                : DomKind::Uint64;
          push_leaf(kind, 0, 0, v);
        } else {
          if (child_w != 4 && child_w != 8) return false;
          const double d =
              flexbuffers::detail::load_le_f(base + target, child_w);
          push_leaf(DomKind::Double, 0, 0, std::bit_cast<std::uint64_t>(d));
        }
        return true;
      }
      case 9: {  // Map
        if (depth >= eff_max_depth) [[unlikely]]
          return false;
        std::size_t mpos = 0;
        if (!flexbuffers::detail::indirect(base, pos, parent_w, size, mpos) ||
            mpos < 3 * child_w)
          return false;
        const std::size_t keys_off_pos = mpos - 3 * child_w;
        const std::size_t keys_w_pos = mpos - 2 * child_w;
        const std::size_t len_pos = mpos - child_w;
        std::size_t keys_pos = 0;
        if (!flexbuffers::detail::indirect(base, keys_off_pos, child_w, size,
                                           keys_pos))
          return false;
        const std::uint64_t kw =
            flexbuffers::detail::load_le_u(base + keys_w_pos, child_w);
        if (kw != 1 && kw != 2 && kw != 4 && kw != 8) return false;
        const std::uint64_t len =
            flexbuffers::detail::load_le_u(base + len_pos, child_w);
        if (len > std::numeric_limits<std::uint32_t>::max()) return false;
        if (len > (size - mpos) / (child_w + 1)) return false;
        if (keys_pos > size || len > (size - keys_pos) / kw) return false;
        const auto cidx = static_cast<std::uint32_t>(data.nodes.size());
        data.nodes.push_back({.kind = DomKind::Object});
        if (len == 0) {
          data.nodes[cidx].set_children(::hosq::detail::kDomNullIdx,
                                        ::hosq::detail::kDomNullIdx);
          data.nodes[cidx].next_sibling = cidx + 1;
          return true;
        }
        std::uint32_t last = ::hosq::detail::kDomNullIdx;
        const std::size_t types_base = mpos + len * child_w;
        Keys keys;
        for (std::size_t i = 0; i < len; ++i) {
          std::size_t kpos = 0;
          if (!flexbuffers::detail::indirect(base, keys_pos + i * kw, kw, size,
                                             kpos))
            return false;
          const auto key = static_cast<std::uint32_t>(data.nodes.size());
          if (!push_key(kpos) || !keys.insert(data, key)) return false;
          last = static_cast<std::uint32_t>(data.nodes.size());
          if (!self(self, mpos + i * child_w, child_w, base[types_base + i],
                    depth + 1))
            return false;
        }
        data.nodes[last].next_sibling = ::hosq::detail::kDomNullIdx;
        data.nodes[cidx].count = static_cast<std::uint32_t>(len);
        data.nodes[cidx].set_children(cidx + 1, last);
        data.nodes[cidx].next_sibling =
            static_cast<std::uint32_t>(data.nodes.size());
        return true;
      }
      case 10: {  // Vector
        if (depth >= eff_max_depth) [[unlikely]]
          return false;
        std::size_t vpos = 0;
        if (!flexbuffers::detail::indirect(base, pos, parent_w, size, vpos) ||
            vpos < child_w)
          return false;
        const std::uint64_t len =
            flexbuffers::detail::load_le_u(base + vpos - child_w, child_w);
        if (len > std::numeric_limits<std::uint32_t>::max()) return false;
        if (len > (size - vpos) / (child_w + 1)) return false;
        const auto cidx = static_cast<std::uint32_t>(data.nodes.size());
        data.nodes.push_back({.kind = DomKind::Array});
        if (len == 0) {
          data.nodes[cidx].set_children(::hosq::detail::kDomNullIdx,
                                        ::hosq::detail::kDomNullIdx);
          data.nodes[cidx].next_sibling = cidx + 1;
          return true;
        }
        std::uint32_t last = ::hosq::detail::kDomNullIdx;
        const std::size_t types_base = vpos + len * child_w;
        std::size_t i = 0;
        // Inline numbers occupy the parent vector's width. Decode a uniform
        // prefix directly, leaving any other tags to the recursive decoder.
        if (len >= 4 && len <= ::hosq::detail::kDomNullIdx - data.nodes.size()) {
          const auto kind = base[types_base] >> 2;
          auto numbers = [&]<std::size_t Width, bool Real>() -> void {
            auto index = static_cast<std::uint32_t>(data.nodes.size());
            data.nodes.reserve(index + len);
            auto* nodes = data.nodes.data();
            for (; i < len && (base[types_base + i] >> 2) == kind; ++i) {
              const auto* p = base + vpos + i * Width;
              std::uint64_t bits = 0;
              if constexpr (Real)
                bits = std::bit_cast<std::uint64_t>(
                    flexbuffers::detail::load_le_f(p, Width));
              else
                bits = std::bit_cast<std::uint64_t>(
                    flexbuffers::detail::load_le_i(p, Width));
              nodes[index] = ::hosq::detail::DomNode::leaf(
                  Real ? DomKind::Double : DomKind::Int64, 0, index + 1, 0,
                  bits);
              ++index;
            }
            last = index - 1;
            data.nodes.set_size_unchecked(index);
          };
          if (kind == 1) {
            if (child_w == 8)
              numbers.template operator()<8, false>();
            else if (child_w == 4)
              numbers.template operator()<4, false>();
            else if (child_w == 2)
              numbers.template operator()<2, false>();
          } else if (kind == 3) {
            if (child_w == 8)
              numbers.template operator()<8, true>();
            else if (child_w == 4)
              numbers.template operator()<4, true>();
          }
        }
        for (; i < len; ++i) {
          last = static_cast<std::uint32_t>(data.nodes.size());
          if (!self(self, vpos + i * child_w, child_w, base[types_base + i],
                    depth + 1))
            return false;
        }
        data.nodes[last].next_sibling = ::hosq::detail::kDomNullIdx;
        data.nodes[cidx].count = static_cast<std::uint32_t>(len);
        data.nodes[cidx].set_children(cidx + 1, last);
        data.nodes[cidx].next_sibling =
            static_cast<std::uint32_t>(data.nodes.size());
        return true;
      }
      case 25: {  // Blob
        std::size_t bpos = 0;
        if (!flexbuffers::detail::indirect(base, pos, parent_w, size, bpos) ||
            bpos < child_w)
          return false;
        const std::uint64_t len =
            flexbuffers::detail::load_le_u(base + bpos - child_w, child_w);
        if (len > size - bpos || len > std::numeric_limits<std::uint32_t>::max())
          return false;
        const auto off = ::hosq::detail::capture_slice(
            data, base + bpos, static_cast<std::size_t>(len));
        push_leaf(DomKind::Binary, 0, static_cast<std::uint32_t>(len), off);
        return true;
      }
      case 26: {  // Bool
        const bool b = flexbuffers::detail::load_le_u(base + pos, parent_w) != 0;
        push_leaf(DomKind::Bool, static_cast<std::uint8_t>(b ? 1 : 0), 0, 0);
        return true;
      }
      default:
        return false;
    }
  };

  // Decode the already-opened root container from root_frame.
  const auto cidx = static_cast<std::uint32_t>(data.nodes.size());
  data.nodes.push_back({.kind = is_obj ? DomKind::Object : DomKind::Array});
  if (root_frame.len > std::numeric_limits<std::uint32_t>::max())
    return fallback();
  const std::size_t types_base =
      root_frame.data_pos + root_frame.len * root_frame.elem_width;
  if (root_frame.fixed_type == 0 &&
      (types_base > size || root_frame.len > size - types_base))
    return fallback();

  if (root_frame.len == 0) {
    data.nodes[cidx].set_children(::hosq::detail::kDomNullIdx,
                                  ::hosq::detail::kDomNullIdx);
  } else {
    std::uint32_t last = ::hosq::detail::kDomNullIdx;
    Keys keys;
    for (std::size_t i = 0; i < root_frame.len; ++i) {
      const std::uint8_t packed = root_frame.fixed_type != 0
                                      ? root_frame.fixed_type
                                      : base[types_base + i];
      if (is_obj) {
        std::size_t kpos = 0;
        std::string_view ksv;
        if (!flexbuffers::detail::indirect(
                base, root_frame.keys_pos + i * root_frame.keys_width,
                root_frame.keys_width, size, kpos) ||
            !flexbuffers::detail::cstring_view(base, kpos, size, ksv))
          return fallback();
        const auto key = static_cast<std::uint32_t>(data.nodes.size());
        if (!push_valid_str(ksv) || !keys.insert(data, key)) return fallback();
      }
      last = static_cast<std::uint32_t>(data.nodes.size());
      if (!decode_value(decode_value,
                        root_frame.data_pos + i * root_frame.elem_width,
                        root_frame.elem_width, packed, 1))
        return fallback();
    }
    data.nodes[last].next_sibling = ::hosq::detail::kDomNullIdx;
    data.nodes[cidx].count = static_cast<std::uint32_t>(root_frame.len);
    data.nodes[cidx].set_children(cidx + 1, last);
  }
  data.nodes[0].next_sibling = ::hosq::detail::kDomNullIdx;

  const std::size_t end_pos = root_frame.data_pos;
  s.flex_frames.pop_back();
  s.token = {end_pos, 0, is_obj ? TokenType::ObjectEnd : TokenType::ArrayEnd, 0};
  s.scalar = {};
  return ::hosq::detail::DomInternalAccess::make(std::move(data));
}

}  // namespace hosq::ext
