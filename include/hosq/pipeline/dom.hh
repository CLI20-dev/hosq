#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "hosq/context.hh"
#include "hosq/detail/conversion/utf8.hh"
#include "hosq/dom.hh"
#include "hosq/error.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/pipeline.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/token.hh"
#include "hosq/value_types.hh"
#include "hosq/view.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

namespace ext {

/// Default format-independent DOM capture fallback. Format backends may
/// specialize this extension point for faster direct tape construction.
template <class R>
struct DecodeDom {
  template <class T, TryPhase Phase>
  auto operator()(const ObjectView&, DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ArrayView&, DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, const DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

 private:
  static auto capture(R& reader, typename R::state_type& state,
                      std::size_t max_depth) -> Dom;
};

}  // namespace ext

namespace decode {
namespace detail {

template <std::size_t MaxDepth = 128>
struct DecodeDomImpl {
  template <class View, class Context>
    requires(std::same_as<std::remove_cvref_t<View>, ScalarView> ||
             (!std::is_const_v<Context> &&
              (std::same_as<std::remove_cvref_t<View>, ObjectView> ||
               std::same_as<std::remove_cvref_t<View>, ArrayView>)))
  auto operator()(const View& view, Context& ctx) const -> Dom;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> Dom;
};

}  // namespace detail

/// Capture any value (or the value already checked by scan::object/array/scalar)
/// into a format-independent hosq::Dom.
inline constexpr auto dom = step<detail::DecodeDomImpl<128>>;

template <std::size_t MaxDepth>
inline constexpr auto dom_with_depth = step<detail::DecodeDomImpl<MaxDepth>>;

}  // namespace decode

namespace encode {
namespace detail {

struct EncodeDomImpl {
  template <class Context>
  auto operator()(DomView dom, Context& ctx) const -> void;
};

}  // namespace detail

/// Encode a hosq::Dom or hosq::DomView value to any Writer.
inline constexpr auto dom = step<detail::EncodeDomImpl>;

}  // namespace encode

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <class R, class State>
void resolve_dom_scalar_token(R& reader, State& state) {
  DecodeContext<void, R> ctx{reader, state};
  if constexpr (requires { ext::ScanScalar<R>::resolved(ctx); })
    (void)ext::ScanScalar<R>::resolved(ctx);
  else
    (void)ext::ScanScalar<R>{}(ctx);
}

template <class T, class R, class State>
auto try_read_extended(R& reader, const State& state, T& out) -> bool {
  if constexpr (requires { reader.read_semantic(state, out); }) {
    if (reader.read_semantic(state, out)) return true;
    if constexpr (requires { reader.clear_error(state); })
      reader.clear_error(state);
  }
  return false;
}

template <class R>
auto decode_dom_string_scalar(R& reader, typename R::state_type& state,
                              std::string& out) -> bool {
  out.clear();
  resolve_dom_scalar_token(reader, state);
  if (reader_error(reader, state)) return false;
  if constexpr (requires { reader.read_string(state, out); }) {
    return reader.read_string(state, out);
  } else {
    DecodeContext<void, R> ctx{reader, state};
    const auto view = ext::ScanScalar<R>{}(ctx);
    if (reader_error(reader, state)) return false;
    std::string_view raw;
    if (!ext::DecodeStringSource<R>{}(view, ctx, raw)) return false;
    out.assign(raw);
    if constexpr (reader_traits_t<R>::format != Format::unknown) {
      out = ext::UnescapeString<R, reader_traits_t<R>::format>{}(std::move(out),
                                                                 ctx);
      if (reader_error(reader, state)) return false;
    }
    return true;
  }
}

template <class R>
auto append_dom_string_node(DomData& data, R& reader,
                            typename R::state_type& state, std::string& scratch)
    -> bool {
  // Fast path for binary/native formats whose strings are unescaped UTF-8 slices
  // in the input buffer: validate directly and append into arena without
  // intermediate std::string allocations.
  if constexpr (reader_traits_t<R>::is_binary_format &&
                requires(std::string_view& sv) {
                  reader.read_string_source(state, sv);
                }) {
    std::string_view sv;
    if (!reader.read_string_source(state, sv)) return false;
    const auto invalid = invalid_utf8_offset(sv);
    if (invalid != sv.size()) {
      report_reader_error(
          reader, state,
          {.code = ErrorCode::invalid_utf8,
           .offset = reader.current_token(state).offset + invalid,
           .detail = "invalid string UTF-8"});
      return false;
    }
    const auto off = data.append_bytes(sv.data(), sv.size());
    data.nodes.push_back({.kind = DomKind::String,
                          .subtree_size = 1,
                          .count = static_cast<std::uint32_t>(sv.size()),
                          .payload = off});
    return true;
  }
  if (!decode_dom_string_scalar(reader, state, scratch)) return false;
  const auto off = data.append_bytes(scratch.data(), scratch.size());
  data.nodes.push_back({.kind = DomKind::String,
                        .subtree_size = 1,
                        .count = static_cast<std::uint32_t>(scratch.size()),
                        .payload = off});
  return true;
}

template <class R>
auto append_dom_scalar(DomData& data, R& reader, typename R::state_type& state,
                       std::string& scratch) -> bool {
  resolve_dom_scalar_token(reader, state);
  if (reader_error(reader, state)) return false;
  const auto& tok = reader.current_token(state);

  auto push_pod = [&]<class T>(DomKind kind, const T& val) -> bool {
    const auto off = data.append_bytes(&val, sizeof(T));
    data.nodes.push_back({.kind = kind,
                          .subtree_size = 1,
                          .count = static_cast<std::uint32_t>(sizeof(T)),
                          .payload = off});
    return true;
  };

  auto push_number = [&](const SemanticNumber& num) -> bool {
    if (const auto* i = std::get_if<std::int64_t>(&num.value)) {
      data.nodes.push_back({.kind = DomKind::Int64,
                            .subtree_size = 1,
                            .payload = std::bit_cast<std::uint64_t>(*i)});
    } else if (const auto* u = std::get_if<std::uint64_t>(&num.value)) {
      if (*u <=
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        data.nodes.push_back({.kind = DomKind::Int64,
                              .subtree_size = 1,
                              .payload = std::bit_cast<std::uint64_t>(
                                  static_cast<std::int64_t>(*u))});
      } else {
        data.nodes.push_back(
            {.kind = DomKind::Uint64, .subtree_size = 1, .payload = *u});
      }
    } else {
      const double d = std::get<double>(num.value);
      data.nodes.push_back({.kind = DomKind::Double,
                            .subtree_size = 1,
                            .payload = std::bit_cast<std::uint64_t>(d)});
    }
    return true;
  };

  // JSON readers classify scalars via JsonTokenContext (string vs literal).
  if constexpr (reader_traits_t<R>::format == Format::json) {
    DecodeContext<void, R> ctx{reader, state};
    const auto view = ext::ScanScalar<R>{}(ctx);
    if (reader_error(reader, state)) return false;
    if (tok.context == static_cast<std::uint8_t>(JsonTokenContext::string)) {
      return append_dom_string_node(data, reader, state, scratch);
    }
    const auto raw =
        reader.input(state).as_string_view().substr(tok.offset, tok.length);
    if (raw.empty()) {
      report_reader_error(reader, state,
                          {.code = ErrorCode::invalid_token,
                           .offset = tok.offset,
                           .detail = "empty JSON literal"});
      return false;
    }
    if (raw.front() == 'n') {
      std::nullptr_t nil{};
      if (!ext::DecodeSemanticScalar<R>{}(view, ctx, nil)) return false;
      data.nodes.push_back({.kind = DomKind::Null, .subtree_size = 1});
      return true;
    }
    if (raw.front() == 't' || raw.front() == 'f') {
      bool b = false;
      if (!ext::DecodeSemanticScalar<R>{}(view, ctx, b)) return false;
      data.nodes.push_back({.kind = DomKind::Bool,
                            .aux = static_cast<std::uint8_t>(b ? 1 : 0),
                            .subtree_size = 1});
      return true;
    }
    const bool has_float_syntax =
        raw.find_first_of(".eE") != std::string_view::npos;
    SemanticNumber num{};
    num.requested = has_float_syntax ? SemanticNumber::Category::floating
                                     : SemanticNumber::Category::integer;
    if (ext::DecodeSemanticScalar<R>{}(view, ctx, num)) return push_number(num);
    // Large integer literals outside int64/uint64 range fall back to double.
    if (!has_float_syntax &&
        reader_error(reader, state).code == ErrorCode::out_of_range) {
      if constexpr (requires { reader.clear_error(state); }) {
        reader.clear_error(state);
        num = {};
        num.requested = SemanticNumber::Category::floating;
        if (ext::DecodeSemanticScalar<R>{}(view, ctx, num))
          return push_number(num);
      }
    }
    return false;
  } else {
    using C = NativeContext;
    const auto ctx_kind = static_cast<C>(tok.context);
    switch (ctx_kind) {
      case C::null: {
        std::nullptr_t nil{};
        if constexpr (requires { reader.read_semantic(state, nil); }) {
          if (!reader.read_semantic(state, nil)) return false;
        }
        data.nodes.push_back({.kind = DomKind::Null, .subtree_size = 1});
        return true;
      }
      case C::boolean: {
        bool b = false;
        if constexpr (requires { reader.read_semantic(state, b); }) {
          if (!reader.read_semantic(state, b)) return false;
        } else {
          report_reader_error(reader, state,
                              {.code = ErrorCode::unsupported_type,
                               .offset = tok.offset,
                               .detail = "reader cannot decode boolean"});
          return false;
        }
        data.nodes.push_back({.kind = DomKind::Bool,
                              .aux = static_cast<std::uint8_t>(b ? 1 : 0),
                              .subtree_size = 1});
        return true;
      }
      case C::number: {
        SemanticNumber num{};
        if constexpr (requires { reader.read_semantic(state, num); }) {
          if (!reader.read_semantic(state, num)) return false;
          return push_number(num);
        }
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode number"});
        return false;
      }
      case C::string: {
        return append_dom_string_node(data, reader, state, scratch);
      }
      case C::binary: {
        BytesValue bin;
        if constexpr (requires { reader.read_bytes(state, bin); }) {
          if (!reader.read_bytes(state, bin)) return false;
          const auto off = data.append_bytes(bin.value.data(), bin.value.size());
          data.nodes.push_back(
              {.kind = DomKind::Binary,
               .aux = bin.subtype,
               .subtree_size = 1,
               .count = static_cast<std::uint32_t>(bin.value.size()),
               .payload = off});
          return true;
        }
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode binary"});
        return false;
      }
      case C::datetime: {
        OffsetDateTimeValue odt{};
        if (try_read_extended(reader, state, odt))
          return push_pod(DomKind::OffsetDateTime, odt);
        LocalDateTimeValue ldt{};
        if (try_read_extended(reader, state, ldt))
          return push_pod(DomKind::LocalDateTime, ldt);
        LocalDateValue ld{};
        if (try_read_extended(reader, state, ld))
          return push_pod(DomKind::LocalDate, ld);
        LocalTimeValue lt{};
        if (try_read_extended(reader, state, lt))
          return push_pod(DomKind::LocalTime, lt);
        InstantValue inst{};
        if (try_read_extended(reader, state, inst))
          return push_pod(DomKind::Instant, inst);
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode datetime"});
        return false;
      }
      case C::extension: {
        InstantValue inst{};
        if (try_read_extended(reader, state, inst))
          return push_pod(DomKind::Instant, inst);
        Decimal128Value dec{};
        if (try_read_extended(reader, state, dec))
          return push_pod(DomKind::Decimal128, dec);
        ObjectIdValue oid{};
        if (try_read_extended(reader, state, oid))
          return push_pod(DomKind::ObjectId, oid);
        BsonTimestampValue ts{};
        if (try_read_extended(reader, state, ts))
          return push_pod(DomKind::BsonTimestamp, ts);
        ExtensionValue ext{};
        if (try_read_extended(reader, state, ext)) {
          const auto off =
              data.append_bytes(ext.payload.data(), ext.payload.size());
          data.nodes.push_back(
              {.kind = DomKind::Extension,
               .aux = std::bit_cast<std::uint8_t>(ext.type),
               .subtree_size = 1,
               .count = static_cast<std::uint32_t>(ext.payload.size()),
               .payload = off});
          return true;
        }
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode extension"});
        return false;
      }
      case C::none: {
        return append_dom_string_node(data, reader, state, scratch);
      }
    }
    return false;
  }
}

template <class R>
auto append_dom_value(DomData& data, R& reader, typename R::state_type& state,
                      std::size_t depth, std::size_t max_depth,
                      std::string& scratch) -> bool {
  if (reader_error(reader, state)) return false;
  const auto tok = reader.current_token(state);
  if (tok.type == TokenType::Scalar)
    return append_dom_scalar(data, reader, state, scratch);

  if (tok.type != TokenType::ObjectBegin && tok.type != TokenType::ArrayBegin) {
    report_reader_error(
        reader, state,
        {.code = ErrorCode::type_mismatch,
         .offset = tok.offset,
         .detail = "decode::dom expected scalar, array, or object"});
    return false;
  }
  if (depth >= max_depth) {
    report_reader_error(reader, state,
                        {.code = ErrorCode::depth_limit_exceeded,
                         .offset = tok.offset,
                         .detail = "DOM max depth exceeded"});
    return false;
  }

  const bool is_object = tok.type == TokenType::ObjectBegin;
  const auto container_idx = static_cast<std::uint32_t>(data.nodes.size());
  data.nodes.push_back({.kind = is_object ? DomKind::Object : DomKind::Array});
  std::uint32_t count = 0;

  if (is_object) {
    while (true) {
      if (!reader.next_token(state)) return false;
      const auto key_tok = reader.current_token(state);
      if (key_tok.type == TokenType::ObjectEnd) break;
      if (key_tok.type != TokenType::Scalar) {
        report_reader_error(reader, state,
                            {.code = ErrorCode::type_mismatch,
                             .offset = key_tok.offset,
                             .detail = "expected object member key"});
        return false;
      }
      if (!append_dom_string_node(data, reader, state, scratch)) return false;
      if (!reader.next_token(state)) return false;
      if (!append_dom_value(data, reader, state, depth + 1, max_depth, scratch))
        return false;
      ++count;
    }
  } else {
    while (true) {
      if (!reader.next_token(state)) return false;
      if (reader.current_token(state).type == TokenType::ArrayEnd) break;
      if (!append_dom_value(data, reader, state, depth + 1, max_depth, scratch))
        return false;
      ++count;
    }
  }

  data.nodes[container_idx].count = count;
  data.nodes[container_idx].subtree_size =
      static_cast<std::uint32_t>(data.nodes.size() - container_idx);
  return true;
}

}  // namespace hosq::detail

namespace hosq::ext {

template <class R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ObjectView&, DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <class R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ArrayView&, DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <class R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ScalarView&, DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <class R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ScalarView&,
                              const DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  auto& reader = const_cast<R&>(ctx.reader());
  auto& state = const_cast<typename R::state_type&>(ctx.reader_state());
  return capture(reader, state, max_depth);
}

template <class R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <class R>
inline auto DecodeDom<R>::capture(R& reader, typename R::state_type& state,
                                  std::size_t max_depth) -> Dom {
  if (::hosq::detail::reader_error(reader, state)) return {};
  auto data = std::make_shared<::hosq::detail::DomData>();
  const std::size_t input_size = reader.input(state).size();
  if (input_size >= 64) {
    data->nodes.reserve(input_size / 8 + 16);
    data->arena.reserve(input_size / 2);
  }
  std::string scratch;
  if (!::hosq::detail::append_dom_value(*data, reader, state, 0, max_depth,
                                        scratch))
    return {};
  return ::hosq::detail::DomInternalAccess::make(std::move(data));
}

}  // namespace hosq::ext

namespace hosq::decode::detail {

template <std::size_t MaxDepth>
template <class View, class Context>
  requires(std::same_as<std::remove_cvref_t<View>, ScalarView> ||
           (!std::is_const_v<Context> &&
            (std::same_as<std::remove_cvref_t<View>, ObjectView> ||
             std::same_as<std::remove_cvref_t<View>, ArrayView>)))
auto DecodeDomImpl<MaxDepth>::operator()(const View& view, Context& ctx) const
    -> Dom {
  using R = typename std::remove_cvref_t<Context>::reader_type;
  return ext::DecodeDom<R>{}(view, ctx, MaxDepth);
}

template <std::size_t MaxDepth>
template <class Context>
  requires(!std::is_const_v<Context>)
auto DecodeDomImpl<MaxDepth>::operator()(Context& ctx) const -> Dom {
  using R = typename std::remove_cvref_t<Context>::reader_type;
  return ext::DecodeDom<R>{}(ctx, MaxDepth);
}

}  // namespace hosq::decode::detail

namespace hosq::encode::detail {

template <class Context>
auto EncodeDomImpl::operator()(DomView dom, Context& ctx) const -> void {
  (void)::hosq::detail::encode_dom_value(dom, ctx.writer());
}

}  // namespace hosq::encode::detail
