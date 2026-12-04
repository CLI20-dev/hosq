#pragma once

#include "hosq/decoder.hh"
#include "hosq/toml/reader.hh"

namespace hosq::toml::experiment {
// Explicit contract: one bare-key root collection of flat inline tables;
// the key lists describe exactly the schema and have at most 64 fields per
// scope. No retry that causes user effects a second time.
template <class T, std::size_t Depth = 64>
  requires(hosq::detail::RequiredDecoderAcceptableT<T>)
auto decode_inline_stream(T& destination, std::string_view input,
                          std::span<const std::string_view> root_keys,
                          std::span<const std::string_view> row_keys,
                          std::string_view collection_key,
                          DecodeOptions options = {}) -> Error {
  using R = Reader<Depth>;
  R reader;
  typename R::state_type state;
  const auto cold = [&](Error fallback) -> Error {
    // The generic lexical parser recovers exact TOML syntax errors and their
    // precedence (never runs callback, constructs a T or writes a value).
    typename R::state_type ordinary;
    reader.reset(ordinary, input);
    auto syntax = reader.error(ordinary);
    return syntax ? std::move(syntax) : std::move(fallback);
  };
  if (!reader.prepare_flat_inline_stream(state, input, root_keys, row_keys,
                                         collection_key)) {
    return cold({ErrorCode::unsupported_feature, 0,
                 "flat inline TOML stream preparation declined"});
  }
  if (!reader.next_token(state)) return cold(reader.error(state));
  auto result = Decoder<R>::decode_nested(destination, reader, state, options);
  if (result) return cold(std::move(result));
  if (!reader.next_token(state)) return cold(reader.error(state));
  if (reader.current_token(state).type != TokenType::End)
    return cold({ErrorCode::trailing_data, reader.current_token(state).offset,
                 "expected end of flat inline TOML stream"});
  return reader.error(state);
}
}  // namespace hosq::toml::experiment
