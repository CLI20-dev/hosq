#pragma once

#include "hosq/captured_value.hh"
#include "hosq/json/detail/validated_value.hh"

namespace hosq::ext {
template <ReaderConcept R>
  requires(reader_traits_t<R>::format == Format::json)
struct ReadMemberValue<R> {
  static auto read(R& reader, typename R::state_type& state,
                   CapturedValue* output) -> bool {
    if (!hosq::next_token<ReadPosition::member_value>(reader, state))
      return false;
    constexpr auto limit = [] {
      if constexpr (requires { R::max_depth; })
        return R::max_depth;
      else
        return std::size_t{128};
    }();
    std::size_t depth = 0;
    json::detail::ValueRange root{};
    if (!json::detail::validate_value<false>(
            reader, state, [&](const auto&, auto range) { root = range; }, limit,
            output ? &depth : nullptr))
      return false;
    if (output)
      *output =
          CapturedValue(Format::json,
                        std::string(reader.input(state).as_string_view().substr(
                            root.offset, root.length)),
                        depth);
    return true;
  }
};
}  // namespace hosq::ext
