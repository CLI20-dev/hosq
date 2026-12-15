#pragma once

#include <charconv>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/detail/conversion/number_parse.hh"
#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/view.hh"

namespace hosq::json::detail {

inline auto valid_number(std::string_view raw) -> bool {
  std::size_t pos = 0;
  if (pos < raw.size() && raw[pos] == '-') ++pos;
  if (pos == raw.size()) return false;
  if (raw[pos] == '0')
    ++pos;
  else {
    if (raw[pos] < '1' || raw[pos] > '9') return false;
    while (pos < raw.size() && raw[pos] >= '0' && raw[pos] <= '9') ++pos;
  }
  auto digits = [&]() -> auto {
    const auto start = pos;
    while (pos < raw.size() && raw[pos] >= '0' && raw[pos] <= '9') ++pos;
    return start != pos;
  };
  if (pos < raw.size() && raw[pos] == '.') {
    ++pos;
    if (!digits()) return false;
  }
  if (pos < raw.size() && (raw[pos] == 'e' || raw[pos] == 'E')) {
    ++pos;
    if (pos < raw.size() && (raw[pos] == '+' || raw[pos] == '-')) ++pos;
    if (!digits()) return false;
  }
  return pos == raw.size();
}

// JSON numbers have one grammar: Float64 consumes the decimal directly,
// including integer spellings, with binary64 rounding and signed zero.
inline auto binary64_prefix(const char* first, const char* end, double& out)
    -> std::from_chars_result {
#if HOSQ_USE_FAST_FLOAT
  const auto result =
      fast_float::from_chars(first, end, out, fast_float::chars_format::json);
  return {.ptr = result.ptr, .ec = result.ec};
#else
  const auto result = std::from_chars(first, end, out);
  if (result.ec == std::errc{} &&
      !valid_number({first, static_cast<std::size_t>(result.ptr - first)}))
    return {first, std::errc::invalid_argument};
  return result;
#endif
}

struct StringSourceCodec {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx,
                  std::string_view& output) const -> bool {
    output = {};
    const auto& reader = ctx.reader();
    const auto& state = ctx.reader_state();
    if (::hosq::detail::reader_error(reader, state)) return false;
    const auto& token = reader.current_token(state);
    if (token.type != TokenType::Scalar ||
        token.context != static_cast<std::uint8_t>(JsonTokenContext::string)) {
      ::hosq::detail::report_reader_error(
          reader, state,
          {ErrorCode::type_mismatch, token.offset, "expected string"});
      return false;
    }
    output =
        reader.input(state).as_string_view().substr(token.offset, token.length);
    return true;
  }
};

struct UnescapeStringCodec {
  static auto plain(std::string_view input) -> bool {
    return ::hosq::detail::string_codec::copyable_prefix<false>(input) ==
           input.size();
  }

  template <class Context>
  auto operator()(std::string input, const Context& ctx) const -> std::string {
    if (plain(input)) return input;
    std::string output;
    if (!::hosq::detail::string_codec::unescape_json_string<
            ::hosq::detail::checks_utf8<typename Context::reader_type>>(
            input, output)) {
      ::hosq::detail::report_reader_error(
          ctx.reader(), ctx.reader_state(),
          {ErrorCode::invalid_escape,
           ctx.reader().current_token(ctx.reader_state()).offset,
           "invalid JSON string body"});
      return {};
    }
    return output;
  }
};

// JSON owns its literal grammar, escapes, token context and string syntax.
struct SemanticScalarCodec {
  template <class T, bool Floating, class Context>
    requires(Floating && std::same_as<T, double>)
  auto decode_typed_number(const ScalarView& view, const Context& ctx,
                           T& out) const -> bool {
    return decode_binary64(view, ctx, out);
  }

  template <class Context>
  auto decode_binary64(const ScalarView&, const Context& ctx, double& out) const
      -> bool {
    const auto& reader = ctx.reader();
    const auto& st = ctx.reader_state();
    if (::hosq::detail::reader_error(reader, st)) return true;
    const auto& token = reader.current_token(st);
    auto fail = [&](ErrorCode code, std::string_view detail) -> auto {
      ::hosq::detail::report_reader_error(reader, st,
                                          {code, token.offset, detail});
      return true;  // This adapter handled the token, including its error.
    };
    if (token.type != TokenType::Scalar ||
        token.context != static_cast<std::uint8_t>(JsonTokenContext::literal))
      return fail(ErrorCode::type_mismatch, "expected numeric literal");
    const auto raw =
        reader.input(st).as_string_view().substr(token.offset, token.length);
    if (raw.empty() ||
        !(raw.front() == '-' || (raw.front() >= '0' && raw.front() <= '9')))
      return fail(ErrorCode::type_mismatch, "expected numeric literal");
    const auto* first = raw.data();
    const char* end = first + raw.size();
    if constexpr (::hosq::detail::use_fast_paths) {
      const auto result = binary64_prefix(first, end, out);
      if (result.ptr == end && result.ec == std::errc{}) return true;
    }
    if (!valid_number(raw))
      return fail(ErrorCode::invalid_number, "invalid JSON number grammar");
    const auto fallback =
        hosq::detail::number_from_chars<double, true>(first, end, out);
    if (fallback.ec == std::errc::result_out_of_range)
      return fail(ErrorCode::out_of_range, "numeric literal out of range");
    if (fallback.ec != std::errc{} || fallback.ptr != end)
      return fail(ErrorCode::invalid_number, "invalid numeric literal");
    return true;
  }

  template <class View, class Context, class T>
  auto operator()(const View&, const Context& ctx, T& output) const -> bool {
    const auto& reader = ctx.reader();
    const auto& state = ctx.reader_state();
    if (::hosq::detail::reader_error(reader, state)) return false;
    const auto& token = reader.current_token(state);
    auto fail = [&](ErrorCode code, std::string_view why) -> auto {
      ::hosq::detail::report_reader_error(reader, state,
                                          {code, token.offset, why});
      return false;
    };
    const bool literal =
        token.type == TokenType::Scalar &&
        token.context == static_cast<std::uint8_t>(JsonTokenContext::literal);
    const bool string =
        token.type == TokenType::Scalar &&
        token.context == static_cast<std::uint8_t>(JsonTokenContext::string);
    const auto raw =
        reader.input(state).as_string_view().substr(token.offset, token.length);
    if constexpr (std::same_as<T, SemanticNumber>) {
      if (!literal)
        return fail(ErrorCode::type_mismatch, "expected numeric literal");
      const bool floating = raw.find_first_of(".eE") != std::string_view::npos;
      if (raw.empty() ||
          !(raw.front() == '-' || (raw.front() >= '0' && raw.front() <= '9')) ||
          floating != (output.requested == SemanticNumber::Category::floating))
        return fail(ErrorCode::type_mismatch,
                    output.requested == SemanticNumber::Category::floating
                        ? "expected floating-point category"
                        : "expected integer category");
      if (!valid_number(raw))
        return fail(ErrorCode::invalid_number, "invalid JSON number grammar");
      std::from_chars_result result{};
      if (floating) {
        double value{};
        result = hosq::detail::number_from_chars(raw.data(),
                                                 raw.data() + raw.size(), value);
        output.value = value;
      } else if (raw.front() == '-') {
        std::int64_t value{};
        result = std::from_chars(raw.data(), raw.data() + raw.size(), value);
        output.value = value;
        output.negative_integer = true;
      } else {
        std::uint64_t value{};
        result = std::from_chars(raw.data(), raw.data() + raw.size(), value);
        output.value = value;
      }
      if (result.ec == std::errc::result_out_of_range)
        return fail(ErrorCode::out_of_range, "numeric literal out of range");
      if (result.ec != std::errc{} || result.ptr != raw.data() + raw.size())
        return fail(ErrorCode::invalid_number, "invalid numeric literal");
      return true;
    } else if constexpr (std::same_as<T, std::string>) {
      if (!string) return fail(ErrorCode::type_mismatch, "expected string");
      std::string semantic;
      if (!::hosq::detail::string_codec::unescape_json_string<
              ::hosq::detail::checks_utf8<typename Context::reader_type>>(
              raw, semantic))
        return fail(ErrorCode::invalid_escape, "invalid JSON string body");
      output = std::move(semantic);
      return true;
    } else if constexpr (std::same_as<T, bool>) {
      if (literal && (raw == "true" || raw == "false")) {
        output = raw == "true";
        return true;
      }
      return fail(ErrorCode::type_mismatch, "expected boolean literal");
    } else if constexpr (std::same_as<T, std::nullptr_t>) {
      if (literal && raw == "null") return true;
      return fail(ErrorCode::type_mismatch, "expected null");
    } else
      return fail(ErrorCode::unsupported_type,
                  "JSON has no codec for this scalar type");
  }
};

}  // namespace hosq::json::detail
