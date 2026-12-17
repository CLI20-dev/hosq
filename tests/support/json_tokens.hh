#pragma once

#include "hosq/format/json/reader.hh"

namespace hosq::test {

// Use the production tokenizer but bypass the specialized JSON pipelines.
// The generic scalar protocol expects a known length at each token.
struct JsonTokens : json::Reader<> {
  auto next_token(state_type& state) const -> bool {
    if (!json::Reader<>::next_token(state)) return false;
    if (current_token(state).type == TokenType::Scalar) {
      (void)ext::ScanScalar<json::Reader<>>::resolved(*this, state);
    }
    return !error(state);
  }
};

}  // namespace hosq::test

namespace hosq {

template <>
struct ReaderTraits<test::JsonTokens> {
  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

template <>
struct ext::DecodeSemanticScalar<test::JsonTokens> : json::detail::SemanticScalarCodec {};

template <>
struct ext::DecodeStringSource<test::JsonTokens> : json::detail::StringSourceCodec {};

template <>
struct ext::UnescapeString<test::JsonTokens, Format::json> : json::detail::UnescapeStringCodec {};

}  // namespace hosq
