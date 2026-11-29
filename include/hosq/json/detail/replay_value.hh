#pragma once
#include <algorithm>

#include "hosq/json/detail/validated_value.hh"
#include "hosq/writer_base.hh"

namespace hosq::json::detail {
template <class R, class W>
auto replay_value(std::string_view source, W& writer) -> bool {
  R reader;
  typename R::state_type state;
  reader.reset(state, source);
  while (reader.next_token(state)) {
    auto token = reader.current_token(state);
    if (token.type == TokenType::End) return true;
    if (token.type == TokenType::Scalar) {
      resolve_scalar(reader, state);
      token = reader.current_token(state);
      if (::hosq::detail::reader_error(reader, state)) break;
      const auto bytes = source.substr(token.offset, token.length);
      const auto buffer =
          writer.write({token.length, token.type, token.context});
      if (::hosq::detail::writer_error(writer)) return false;
      if (buffer.size() < bytes.size()) {
        ::hosq::detail::report_writer_error(
            writer, {ErrorCode::write_failed, writer.output().size(),
                     "JSON Writer returned a short scalar buffer"});
        return false;
      }
      std::copy(bytes.begin(), bytes.end(), buffer.begin());
      if (!writer.commit(bytes.size())) {
        if (::hosq::detail::writer_error(writer).is_ok())
          ::hosq::detail::report_writer_error(
              writer, {ErrorCode::write_failed, writer.output().size(),
                       "JSON Writer refused scalar commit"});
        return false;
      }
    } else {
      (void)writer.write({0, token.type, 0});
      if (::hosq::detail::writer_error(writer)) return false;
    }
  }
  ::hosq::detail::report_writer_error(
      writer, {ErrorCode::invalid_state, writer.output().size(),
               "validated JSON source could not be replayed"});
  return false;
}
}  // namespace hosq::json::detail
