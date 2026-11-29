#pragma once

#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_set>
#include <utility>

#include "hosq/captured_value.hh"
#include "hosq/decode_outcome.hh"
#include "hosq/entry.hh"
#include "hosq/mapping_value.hh"
#include "hosq/meta_match.hh"
#include "hosq/scalar_codec.hh"

namespace hosq::unknown {
struct Reject {
  template <class Context>
  auto consume(std::string, Context& ctx) -> void {
    hosq::detail::report_reader_error(
        ctx.reader(), ctx.reader_state(),
        {ErrorCode::unknown_member,
         ctx.reader().current_token(ctx.reader_state()).offset,
         "undeclared record member"});
  }
};

namespace detail {
template <class Context>
auto read_member(Context& ctx, CapturedValue* output) -> bool {
  auto& reader = ctx.reader();
  auto& state = ctx.reader_state();
  using Codec = ext::ReadMemberValue<typename Context::reader_type>;
  if constexpr (requires { Codec::read(reader, state, output); }) {
    if (Codec::read(reader, state, output)) return true;
    if (!hosq::detail::reader_error(reader, state))
      hosq::detail::report_reader_error(
          reader, state,
          {ErrorCode::invalid_state, reader.current_token(state).offset,
           "validated member codec failed without reporting an error"});
    return false;
  }
  hosq::detail::report_reader_error(
      reader, state,
      {ErrorCode::unsupported_type, reader.current_token(state).offset,
       "reader has no validated member codec"});
  return false;
}
}  // namespace detail

struct Skip {
  template <class Context>
  auto consume(std::string, Context& ctx) -> void {
    detail::read_member(ctx, nullptr);
  }
};

struct Capture {
  MappingValue<std::string, CapturedValue> remainder;

  template <class Context>
  auto consume(std::string key, Context& ctx) -> void {
    CapturedValue value;
    if (detail::read_member(ctx, &value))
      remainder.emplace_back(std::move(key), std::move(value));
  }

  template <class W, class Fields>
  auto encode(W& writer, const Fields& fields) const -> bool {
    if (remainder.empty()) return true;
    std::unordered_set<std::string_view> names;
    std::apply(
        [&](const auto&... field) {
          (names.insert(
               std::remove_cvref_t<decltype(field)>::key_literal.view()),
           ...);
        },
        hosq::detail::as_tuple(fields));
    for (const auto& [name, value] : remainder) {
      if (!names.insert(name).second)
        return hosq::detail::encode_error(writer, ErrorCode::duplicate_member,
                                          "duplicate remainder member");
      if (value.format() != writer_traits_t<W>::format)
        return hosq::detail::encode_error(
            writer, ErrorCode::unsupported_type,
            "remainder requires its source format");
      if (!ext::EncodeValue<W>{}(name, writer)) return false;
      if constexpr (requires { writer.write_captured(value); }) {
        if (!writer.write_captured(value)) return false;
      } else {
        return hosq::detail::encode_error(writer, ErrorCode::unsupported_type,
                                          "writer has no captured value codec");
      }
    }
    return true;
  }
};
}  // namespace hosq::unknown

namespace hosq {
template <class Fields, class Policy>
struct RecordValue {
  Fields fields{};
  [[no_unique_address]] Policy unknown{};
};

namespace decode::detail {
template <class Fields, class Policy>
struct MembersImpl {
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const ObjectView&, Context& ctx) const
      -> RecordValue<Fields, Policy> {
    auto& reader = ctx.reader();
    auto& state = ctx.reader_state();
    RecordValue<Fields, Policy> result;
    auto fields = hosq::detail::as_tuple(result.fields);
    constexpr bool ordered = hosq::detail::AsEntryTupleT<Fields>;
    constexpr auto count = std::tuple_size_v<decltype(fields)>;
    static_assert(
        ordered || hosq::detail::AsTryEntryTupleT<Fields> || count == 0,
        "use an ordered or key-dispatched aggregate of named fields");
    std::unordered_set<std::string> seen;
    std::size_t next = 0;
    auto fail = [&](ErrorCode code, std::string_view why) {
      hosq::detail::report_reader_error(
          reader, state, {code, reader.current_token(state).offset, why});
    };
    auto make_handler = [&]<std::size_t I>() {
      auto& field = std::get<I>(fields);
      using F = std::remove_cvref_t<decltype(field)>;
      static_assert(
          requires { F::key_literal; },
          "record policies require constant-key fields");
      return meta::make_handler<F::key_literal>([&] {
        if constexpr (ordered) {
          if (next != I) {
            fail(ErrorCode::unexpected_token, "record fields are out of order");
            return;
          }
          ++next;
          if (hosq::next_token<ReadPosition::member_value>(reader, state)) {
            auto& value = hosq::detail::EntryAccess::value_elem(field);
            auto field_ctx =
                Decoder<typename Context::reader_type>::make_decode_context(
                    value, reader, state);
            (void)hosq::detail::invoke_required_decode(value, field_ctx);
          }
        } else {
          bool decoded = false;
          Decoder<typename Context::reader_type>::make_constkey_entry_handler(
              field, reader, state, decoded)();
          if (!decoded && !hosq::detail::reader_error(reader, state))
            fail(ErrorCode::type_mismatch,
                 "declared record member did not match");
        }
      });
    };
    auto handlers = [&]<std::size_t... I>(std::index_sequence<I...>) {
      return std::tuple{make_handler.template operator()<I>()...};
    }(std::make_index_sequence<count>{});
    while (!hosq::detail::reader_error(reader, state) &&
           hosq::next_token<Expect::next_member_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ObjectEnd) {
        if constexpr (ordered)
          if (next != count)
            fail(ErrorCode::missing_required, "missing record member");
        break;
      }
      DecodeContext<void, typename Context::reader_type, TryPhase::first>
          key_ctx{reader, state};
      const auto view = scan::scalar.invoke(key_ctx);
      std::string key;
      if (hosq::detail::reader_error(reader, state) ||
          !ext::DecodeSemanticScalar<typename Context::reader_type>{}(
              view, key_ctx, key))
        break;
      if (!seen.insert(key).second) {
        fail(ErrorCode::duplicate_member, "duplicate record member");
        break;
      }
      if constexpr (count > 0)
        if (meta::match(key, handlers)) continue;
      result.unknown.consume(std::move(key), ctx);
    }
    return result;
  }
};
}  // namespace decode::detail

namespace decode {
/// Decode known fields and pass each undeclared name to the record policy.
template <class Fields, class Policy = unknown::Reject>
inline constexpr auto members = step<detail::MembersImpl<Fields, Policy>>;
}  // namespace decode

namespace encode::detail {
struct MembersImpl {
  template <class Fields, class Policy, class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const RecordValue<Fields, Policy>& record, Context& ctx) const
      -> void {
    auto& writer = ctx.writer();
    if (!hosq::detail::encode_token(writer, TokenType::ObjectBegin)) return;
    Encoder<std::remove_cvref_t<decltype(writer)>> encoder{writer};
    bool ok = std::apply(
        [&](const auto&... field) {
          return (encoder.encode_one_member(field) && ...);
        },
        hosq::detail::as_tuple(record.fields));
    if constexpr (requires { record.unknown.encode(writer, record.fields); })
      ok = ok && record.unknown.encode(writer, record.fields);
    if (!ok) {
      if (!hosq::detail::writer_error(writer))
        hosq::detail::encode_error(writer, ErrorCode::write_failed,
                                   "record member encoder failed");
      return;
    }
    (void)hosq::detail::encode_token(writer, TokenType::ObjectEnd);
  }
};
}  // namespace encode::detail
namespace encode {
/// Encode declared fields, then emit any members retained by the policy.
inline constexpr auto members = step<detail::MembersImpl>;
}  // namespace encode
}  // namespace hosq
