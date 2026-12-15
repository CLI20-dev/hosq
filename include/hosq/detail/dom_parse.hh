#pragma once

#include <concepts>
#include <cstddef>
#include <span>
#include <utility>

#include "hosq/decoder.hh"
#include "hosq/dom.hh"
#include "hosq/pipeline/dom.hh"
#include "hosq/pipeline/store.hh"

namespace hosq::detail {

/// Parse one complete document into an owning, schema-free value.
/// The reader selects input validation and format-specific optimizations.
template <ReaderConcept R>
[[nodiscard]] auto parse_value(Dom& dom, typename R::input_type input,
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
[[nodiscard]] auto parse_value(Dom& dom, void* buffer, std::size_t size,
                               DecodeOptions options = {}) -> Error;

/// Borrow a writable buffer with fixed reader and node capacity.
/// Consume the previous result even if the new input fails validation.
template <ReaderConcept R, bool Prepared = false, std::size_t N>
  requires requires(detail::DomData& data, std::span<char> input) {
    { ext::DecodeDom<R>::borrow_fixed(data, input) } -> std::same_as<Error>;
  }
[[nodiscard]] auto parse_value(StaticDom<N>& dom, void* buffer, std::size_t size)
    -> Error;

template <ReaderConcept R>
auto parse_value(Dom& dom, typename R::input_type input, DecodeOptions options)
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
  if (auto err = parse_value<R>(root, input, options)) {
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
auto parse_value(Dom& dom, void* buffer, std::size_t size, DecodeOptions options)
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
  auto error = parse_value<BoundedReader>(
      diagnostic, typename BoundedReader::input_type{input ? input : "", size},
      options);
  detail::DomInternalAccess::restore_reservation(dom, capacity);
  if (error) return error;
  return {.code = ErrorCode::invalid_state,
          .offset = 0,
          .detail = "could not build borrowed DOM"};
}

template <ReaderConcept R, bool Prepared, std::size_t N>
  requires requires(detail::DomData& data, std::span<char> input) {
    { ext::DecodeDom<R>::borrow_fixed(data, input) } -> std::same_as<Error>;
  }
auto parse_value(StaticDom<N>& dom, void* buffer, std::size_t size) -> Error {
  dom.reset();
  if (!buffer && size)
    return {.code = ErrorCode::invalid_state,
            .offset = 0,
            .detail = "null input buffer"};
  using Backend = ext::DecodeDom<R>;
  std::span<char> input(static_cast<char*>(buffer), size);
  auto& data = detail::DomInternalAccess::storage(dom);
  auto error = Backend::template borrow_fixed<Prepared>(data, input);
  if (error) dom.reset();
  return error;
}

}  // namespace hosq::detail
