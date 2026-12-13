#pragma once

#include <concepts>
#include <cstddef>
#include <span>
#include <utility>

#include "hosq/bytes_view.hh"
#include "hosq/context.hh"
#include "hosq/decoder.hh"
#include "hosq/dom.hh"
#include "hosq/element.hh"
#include "hosq/encode_error.hh"
#include "hosq/encoder.hh"
#include "hosq/entry.hh"
#include "hosq/error.hh"
#include "hosq/field_access.hh"
#include "hosq/map.hh"
#include "hosq/mapping_value.hh"
#include "hosq/match_result.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/dom.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/match.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/unknown.hh"
#include "hosq/pipeline/validate.hh"
#include "hosq/pipeline_util.hh"
#include "hosq/reader_base.hh"
#include "hosq/string_literal.hh"
#include "hosq/token.hh"
#include "hosq/types.hh"
#include "hosq/view.hh"
#include "hosq/writer_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

/// Parse one complete document into an owning, schema-free value.
/// The reader selects input validation and format-specific optimizations.
template <ReaderConcept R>
[[nodiscard]] auto parse(Dom& dom, typename R::input_type input,
                         DecodeOptions options = {}) -> Error;

/// Borrow exactly size writable bytes. JSON needs no padding or terminator.
/// The reader may use the tail as temporary scratch during parsing and
/// may overwrite consumed bytes, including on the first access to a string.
/// Keep the buffer alive, at a stable address and exclusively available
/// to this document until it is destroyed or compacted.
template <ReaderConcept R>
  requires requires(Dom& dom, std::span<char> input) {
    ext::DecodeDom<R>::borrow(dom, input);
  }
[[nodiscard]] auto parse(Dom& dom, void* buffer, std::size_t size,
                         DecodeOptions options = {}) -> Error;

template <WriterConcept W>
[[nodiscard]] auto dump(DomView dom, W& writer) -> Error;

template <WriterConcept W>
[[nodiscard]] auto dump(const Dom& dom, W& writer) -> Error;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {

template <ReaderConcept R>
auto parse(Dom& dom, typename R::input_type input, DecodeOptions options)
    -> Error {
  // A fresh destination has no published value or reservation to preserve.
  // Let the backend populate it directly. Replay failures for diagnostics.
  using Backend = detail::ActiveEntryInput<R>;
  if constexpr (requires(detail::DomData& data) {
    { Backend::try_decode_dom(input, data) } -> std::same_as<bool>;
                }) {
    if (dom.empty() && !dom.node_capacity() &&
        Backend::try_decode_dom(input, detail::DomInternalAccess::storage(dom)))
      return Error::ok();
  }
  Elem<decode::dom | store::assign, encode::dom> root;
  const auto capacity = dom.node_capacity();
  detail::DomInternalAccess::stage(dom, root.value());
  if (auto err = decode_document_into<R>(root, input, options)) {
    detail::DomInternalAccess::restore_reservation(dom, capacity);
    return err;
  }
  dom = std::move(root.value());
  return Error::ok();
}

template <ReaderConcept R>
  requires requires(Dom& dom, std::span<char> input) {
    ext::DecodeDom<R>::borrow(dom, input);
  }
auto parse(Dom& dom, void* buffer, std::size_t size, DecodeOptions options)
    -> Error {
  auto* input = static_cast<char*>(buffer);
  if (input == nullptr && size != 0)
    return {.code = ErrorCode::invalid_state,
            .offset = 0,
            .detail = "null input buffer"};
  const auto capacity = dom.node_capacity();
  if (ext::DecodeDom<R>::borrow(dom, {input, size})) return Error::ok();
  // Capture only inspects the source before publishing. The normal decoder
  // therefore reports its original error, offset and path on the cold path.
  using BoundedReader = typename ext::DecodeDom<R>::BoundedReader;
  Dom diagnostic;
  detail::DomInternalAccess::stage(dom, diagnostic);
  auto error = parse<BoundedReader>(
      diagnostic, typename BoundedReader::input_type{input ? input : "", size},
      options);
  detail::DomInternalAccess::restore_reservation(dom, capacity);
  if (error) return error;
  return {.code = ErrorCode::invalid_state,
          .offset = 0,
          .detail = "could not build borrowed DOM"};
}

template <WriterConcept W>
auto dump(DomView dom, W& writer) -> Error {
  if (!detail::encode_dom_value(dom, writer)) return detail::dump_error(writer);
  (void)writer.write(WriteRequest{
      .length = 0,
      .type = TokenType::End,
      .context = 0,
  });
  return writer.error();
}

template <WriterConcept W>
auto dump(const Dom& dom, W& writer) -> Error {
  return dump(dom.view(), writer);
}

}  // namespace hosq
