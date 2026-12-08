#pragma once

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
template <ReaderConcept R>
[[nodiscard]] auto parse(Dom& dom, typename R::input_type input,
                         DecodeOptions options = {}) -> Error;

template <WriterConcept W>
[[nodiscard]] auto encode_into(DomView dom, W& writer) -> bool;

template <WriterConcept W>
[[nodiscard]] auto encode_into(const Dom& dom, W& writer) -> bool;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {

template <ReaderConcept R>
auto parse(Dom& dom, typename R::input_type input, DecodeOptions options)
    -> Error {
  Elem<decode::dom | store::assign, encode::dom> root;
  if (auto err = decode_document_into<R>(root, input, options)) return err;
  dom = std::move(root.value());
  return Error::ok();
}

template <WriterConcept W>
auto encode_into(DomView dom, W& writer) -> bool {
  if (!detail::encode_dom_value(dom, writer)) return false;
  (void)writer.write(WriteRequest{
      .length = 0,
      .type = TokenType::End,
      .context = 0,
  });
  return !detail::writer_error(writer).has_error();
}

template <WriterConcept W>
auto encode_into(const Dom& dom, W& writer) -> bool {
  return encode_into(dom.view(), writer);
}

}  // namespace hosq
