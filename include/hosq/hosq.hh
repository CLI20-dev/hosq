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
/// to this document until it is reset, destroyed or compacted.
template <ReaderConcept R>
  requires requires(Dom& dom, std::span<char> input) {
    ext::DecodeDom<R>::borrow(dom, input);
  }
[[nodiscard]] auto parse(Dom& dom, void* buffer, std::size_t size,
                         DecodeOptions options = {}) -> Error;

/// Borrow a writable buffer with fixed reader and node capacity.
/// Reset first to avoid a temporary N-node array when replacing a live value.
template <ReaderConcept R, std::size_t N>
  requires requires(detail::DomData& data, std::span<char> input) {
    { ext::DecodeDom<R>::borrow_fixed(data, input) } -> std::same_as<Error>;
  }
[[nodiscard]] auto parse(StaticDom<N>& dom, void* buffer, std::size_t size)
    -> Error;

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
  // An empty destination has no published value to protect. Save the
  // reservation in case a failed direct decode releases its storage.
  const auto capacity = dom.node_capacity();
  using Backend = detail::ActiveEntryInput<R>;
  if constexpr (requires(detail::DomData& data) {
                  { Backend::try_decode_dom(input, data) } -> std::same_as<bool>;
                }) {
    if (dom.empty() &&
        Backend::try_decode_dom(input, detail::DomInternalAccess::storage(dom)))
      return Error::ok();
  }
  Elem<decode::dom | store::assign, encode::dom> root;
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

namespace detail {

// Preserve a published value on failure. Only this path needs a second slab.
template <class Backend, std::size_t N>
[[gnu::noinline]] auto replace_static_dom(StaticDom<N>& dom,
                                          std::span<char> input) -> Error {
  StaticDom<N> next;
  auto& source = DomInternalAccess::storage(next);
  if (auto error = Backend::borrow_fixed(source, input)) return error;
  auto& target = DomInternalAccess::storage(dom);
  target.nodes = source.nodes;
  target.wire = std::move(source.wire);
  return Error::ok();
}

}  // namespace detail

template <ReaderConcept R, std::size_t N>
  requires requires(detail::DomData& data, std::span<char> input) {
    { ext::DecodeDom<R>::borrow_fixed(data, input) } -> std::same_as<Error>;
  }
auto parse(StaticDom<N>& dom, void* buffer, std::size_t size) -> Error {
  if (!buffer && size)
    return {.code = ErrorCode::invalid_state,
            .offset = 0,
            .detail = "null input buffer"};
  using Backend = ext::DecodeDom<R>;
  std::span<char> input(static_cast<char*>(buffer), size);
  if (!dom.empty()) return detail::replace_static_dom<Backend>(dom, input);
  auto& data = detail::DomInternalAccess::storage(dom);
  auto error = Backend::borrow_fixed(data, input);
  if (error) dom.reset();
  return error;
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
