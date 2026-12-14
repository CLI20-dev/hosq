#pragma once

#include <cstddef>
#include <span>
#include <type_traits>

namespace hosq {

namespace detail {

template <class T>
struct ConstructFn;

}  // namespace detail

template <std::size_t N>
struct StringLiteral;

template <StringLiteral K>
using Key = std::integral_constant<decltype(K), K>;

template <auto... Fns>
  requires(sizeof...(Fns) > 0)
struct Pipeline;

struct BytesView;

template <class Key, class Value>
struct Entry;

template <auto Decoder, auto Encoder>
struct Elem;

enum class TryPhase;

template <class T>
struct MatchResult;

template <class Keys, class Values>
struct Map;

template <class Key, class Value, std::size_t Extent = std::dynamic_extent>
class MappingValue;

template <class T, class R, TryPhase Phase>
struct DecodeContext;

template <class T, class W>
struct EncodeContext;

namespace detail {

template <class R>
class Decoder;

template <class W>
class Encoder;

}  // namespace detail

}  // namespace hosq
