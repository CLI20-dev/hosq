#pragma once

#include "hosq/detail/type_traits.hh"
#include "hosq/element.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"

namespace hosq::detail {

// Normalize a schema once for entries, fields, containers and variants.
// An explicit Elem keeps its own pipeline. Aggregates use ordinary traversal.
template <class T>
struct SchemaCodec {};

template <ElemT T>
struct SchemaCodec<T> {
  using type = T;
};

template <class T>
  requires(!ElemT<T> && RequiredDecoderAcceptableT<T>)
struct SchemaCodec<T> {
  static constexpr auto decoder = []() -> auto {
    if constexpr (ObjectSchemaT<T>)
      return scan::object | decode::to<T> | store::assign;
    else
      return scan::array | decode::to<T> | store::assign;
  }();
  using type = Elem<decoder, encode::value>;
};

template <class T>
concept SchemaCodecT = requires { typename SchemaCodec<T>::type; };

template <SchemaCodecT T>
using schema_codec_t = typename SchemaCodec<T>::type;

}  // namespace hosq::detail
