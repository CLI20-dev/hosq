#pragma once

#include <string>
#include <string_view>
#include <utility>

#include "hosq/detail/document_storage.hh"
#include "hosq/error.hh"
#include "hosq/pipeline.hh"
#include "hosq/pipeline/detail/scalar_value.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/validate.hh"
#include "hosq/reader_base.hh"
#include "hosq/token.hh"

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::types::detail {

struct DocumentText {
  using storage_independent_step = DocumentText;
  using collect_scalar_step = DocumentText;

  template <class Context>
  auto operator()(std::string_view source, const Context& ctx) const
      -> std::string_view {
    using R = typename Context::reader_type;
    auto& state = ctx.reader_state();
    if (::hosq::detail::reader_error(ctx.reader(), state)) return {};
    auto* storage = ::hosq::detail::document_storage(state);
    if (!storage) {
      ::hosq::detail::report_reader_error(
          ctx.reader(), state,
          {ErrorCode::invalid_state, ctx.reader().current_token(state).offset,
           "String requires Document storage"});
      return {};
    }
    // Some readers have already resolved escapes in their scalar pool.
    if constexpr (requires(std::string_view& text) {
                    ctx.reader().read_decoded_string(state, text);
                  }) {
      std::string_view text;
      if (!ctx.reader().read_decoded_string(state, text)) return {};
      return storage->save(text);
    }
    using Codec = ext::UnescapeString<R, reader_traits_t<R>::format>;
    if constexpr (requires { Codec::plain(source); }) {
      if (Codec::plain(source)) return storage->save(source);
    }
    if constexpr (
        decode::detail::UnescapeStringImpl<Format::json>::passthrough<R> &&
        decode::detail::UnescapeStringImpl<Format::toml>::passthrough<R> &&
        decode::detail::UnescapeStringImpl<Format::yaml>::passthrough<R>)
      return storage->save(source);
    else {
      std::string text(source);
      text = decode::detail::UnescapeStringImpl<Format::json>{}(std::move(text),
                                                                ctx);
      text = decode::detail::UnescapeStringImpl<Format::toml>{}(std::move(text),
                                                                ctx);
      text = decode::detail::UnescapeStringImpl<Format::yaml>{}(std::move(text),
                                                                ctx);
      return storage->keep(std::move(text));
    }
  }
};

}  // namespace hosq::types::detail

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::types {

/// Decoded UTF-8 text held by the enclosing Document.
using String =
    detail::ScalarValue<decode::string_source | step<detail::DocumentText> |
                        step<validate::detail::ReaderUtf8Impl>>;

}  // namespace hosq::types
