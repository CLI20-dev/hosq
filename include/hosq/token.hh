#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

enum class Format : std::uint8_t {
  unknown,
  json,
  bson,
  msgpack,
  toml,
  yaml,
  cbor,
  flexbuffers,
  cli,
};

enum class TokenType : std::uint8_t {
  ObjectBegin,
  ObjectEnd,
  ArrayBegin,
  ArrayEnd,
  Scalar,
  End,
  Error,
};

enum class JsonTokenContext : std::uint8_t {
  none = 0,
  string,   // "foo"
  literal,  // number / true / false / null
};

inline constexpr std::size_t unresolved_length =
    std::numeric_limits<std::size_t>::max();

struct Token {
  std::size_t offset;
  mutable std::size_t length;
  TokenType type;
  std::uint8_t context;
};

namespace detail {

// Scalar contexts for formats whose numbers are already typed on the wire.
enum class NativeContext : std::uint8_t {
  none,
  string,
  number,
  boolean,
  null,
  binary,
  extension,
  datetime
};

}  // namespace detail

}  // namespace hosq
