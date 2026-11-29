#pragma once

#include <array>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

#include "hosq/meta_match.hh"
#include "hosq/pipeline/typed_containers.hh"

namespace hosq::decode::detail {

template <hosq::detail::NamedRecordT T>
struct RecordImpl {
  template <class Field, class Context>
  static auto member_handler(Field& field, bool& seen, Context& ctx) -> auto {
    static_assert(hosq::detail::RequiredElemT<typename Field::value_type>,
                  "record member values cannot be matching pipelines");
    return meta::make_handler<Field::key_literal>([&] {
      auto& reader = ctx.reader();
      auto& state = ctx.reader_state();
      if (seen) {
        hosq::detail::report_reader_error(
            reader, state,
            {ErrorCode::duplicate_member, reader.current_token(state).offset,
             Field::key()});
        return;
      }
      seen = true;
      if (hosq::next_token<Expect::member_value>(reader, state))
        hosq::detail::decode_container_into(
            hosq::detail::EntryAccess::value_elem(field), reader, state);
    });
  }

  template <class Field, class Context>
  static auto finish_field(Field& field, bool seen, Context& ctx) -> bool {
    if (seen) return true;
    if constexpr (hosq::detail::IsOptionalField<Field>::value) {
      *field = std::nullopt;
      return true;
    } else {
      hosq::detail::report_reader_error(
          ctx.reader(), ctx.reader_state(),
          {ErrorCode::missing_required,
           ctx.reader().current_token(ctx.reader_state()).offset, Field::key()});
      return false;
    }
  }

  template <class Tuple, class Context, std::size_t... I>
  static auto read_fields(Tuple& fields, Context& ctx, std::index_sequence<I...>)
      -> void {
    auto& reader = ctx.reader();
    auto& state = ctx.reader_state();
    std::array<bool, sizeof...(I)> seen{};
    auto handlers =
        std::tuple{member_handler(std::get<I>(fields), seen[I], ctx)...};
    while (!hosq::detail::reader_error(reader, state) &&
           hosq::next_token<Expect::next_member_or_end>(reader, state)) {
      if (reader.current_token(state).type == TokenType::ObjectEnd) {
        (void)(finish_field(std::get<I>(fields), seen[I], ctx) && ...);
        return;
      }
      DecodeContext<void, typename Context::reader_type, TryPhase::first>
          key_ctx{reader, state};
      const auto key =
          (scan::scalar | step<ScalarCodecImpl<std::string>>).invoke(key_ctx);
      if (hosq::detail::reader_error(reader, state)) return;
      if (!meta::match(key, handlers)) {
        hosq::detail::report_reader_error(
            reader, state,
            {ErrorCode::unknown_member, reader.current_token(state).offset,
             "unknown record member"});
        return;
      }
    }
  }

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(const ObjectView&, Context& ctx) const -> T {
    T record{};
    auto fields = hosq::detail::as_tuple(record);
    read_fields(fields, ctx,
                std::make_index_sequence<std::tuple_size_v<decltype(fields)>>{});
    return record;
  }
};

}  // namespace hosq::decode::detail

namespace hosq::decode {
/// Decode named fields by semantic key and check their presence at object end.
template <hosq::detail::NamedRecordT T>
inline constexpr auto record = step<detail::RecordImpl<T>>;
}  // namespace hosq::decode
