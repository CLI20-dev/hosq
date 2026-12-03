#pragma once

#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

#include "hosq/decode_outcome.hh"
#include "hosq/entry.hh"
#include "hosq/pipeline/typed_containers.hh"
#include "hosq/pipeline_util.hh"

namespace hosq::decode::detail {

template <class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (::hosq::detail::EntryCodecT<Candidates> && ...))
struct VariantImpl {
  using storage_type = std::variant<
      typename ::hosq::detail::EntryCodec<Candidates>::type::storage_type...>;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> storage_type {
    auto& reader = ctx.reader();
    auto& state = ctx.reader_state();
    using Reader = std::remove_cvref_t<decltype(reader)>;

    if (::hosq::detail::reader_error(reader, state)) return {};
    const auto initial_token = reader.current_token(state);
    if (initial_token.type == TokenType::End ||
        initial_token.type == TokenType::Error) {
      ::hosq::detail::report_reader_error(
          reader, state,
          ::hosq::detail::ErrorInfo{ErrorCode::unexpected_eof,
                                    initial_token.offset,
                                    "expected value for variant"});
      return {};
    }

    const auto checkpoint = state.checkpoint();
    storage_type out{};
    bool matched = false;

    auto try_one = [&]<std::size_t I, class RawCandidate>() -> bool {
      using ElemType = typename ::hosq::detail::EntryCodec<RawCandidate>::type;
      ElemType elem{};
      DecodeContext<typename ElemType::storage_type, Reader, TryPhase::first>
          sub_ctx{elem.storage(), reader, state};
      const auto outcome = ::hosq::detail::invoke_decode(elem, sub_ctx);
      if (outcome.status != DecodeStatus::no_match &&
          ::hosq::detail::reader_error(reader, state).is_ok()) {
        out.template emplace<I>(std::move(elem.storage()));
        matched = true;
        return true;
      }
      state.rollback(checkpoint);
      if constexpr (requires { reader.clear_error(state); }) {
        reader.clear_error(state);
      }
      if constexpr (requires {
                      { reader.current_token(state) } -> std::same_as<Token&>;
                    }) {
        auto& tok = reader.current_token(state);
        if (tok.offset != initial_token.offset ||
            tok.type != initial_token.type ||
            tok.context != initial_token.context) {
          tok = initial_token;
        }
      }
      return false;
    };

    [&]<std::size_t... I>(std::index_sequence<I...>) {
      (void)(try_one.template operator()<I, Candidates>() || ...);
    }(std::index_sequence_for<Candidates...>{});

    if (matched) return out;

    ::hosq::detail::report_reader_error(
        reader, state,
        ::hosq::detail::ErrorInfo{ErrorCode::candidate_rejected,
                                  initial_token.offset,
                                  "no variant candidate matched input value"});
    return {};
  }
};

}  // namespace hosq::decode::detail

namespace hosq::decode {

/// Try candidate Elem or aggregate schemas in declaration order and return a
/// std::variant holding the first matching candidate's decoded value.
template <class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (::hosq::detail::EntryCodecT<Candidates> && ...))
inline constexpr auto variant = step<detail::VariantImpl<Candidates...>>;

}  // namespace hosq::decode

namespace hosq::encode::detail {

template <class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (::hosq::detail::EntryCodecT<Candidates> && ...))
struct VariantEncodeImpl {
  using variant_type = std::variant<
      typename ::hosq::detail::EntryCodec<Candidates>::type::storage_type...>;

  template <class Value, class Context>
  auto operator()(const Value& value, Context& ctx) const -> void {
    auto& writer = ctx.writer();
    if (value.valueless_by_exception()) {
      (void)::hosq::detail::encode_error(writer, ErrorCode::invalid_state,
                                         "cannot encode valueless std::variant");
      return;
    }
    const std::size_t active = value.index();
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      (void)((active == I
                  ? (::hosq::detail::encode_container_element<
                         typename ::hosq::detail::EntryCodec<Candidates>::type>(
                         std::get<I>(value), writer),
                     true)
                  : false) ||
             ...);
    }(std::index_sequence_for<Candidates...>{});
  }
};

}  // namespace hosq::encode::detail

namespace hosq::encode {

/// Encode the active alternative of a std::variant using its matching
/// candidate's encoder pipeline.
template <class... Candidates>
  requires(sizeof...(Candidates) > 0 &&
           (::hosq::detail::EntryCodecT<Candidates> && ...))
inline constexpr auto variant = step<detail::VariantEncodeImpl<Candidates...>>;

}  // namespace hosq::encode
