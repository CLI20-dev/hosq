#pragma once

#include <concepts>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/pipeline.hh"
#include "hosq/reader_base.hh"
#include "hosq/view.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::ext {

/// Read a borrowed source representation after checking the string category.
/// JSON returns its escaped body, TOML its complete quoted literal (or bare
/// key), and binary formats their string payload. The input owns these bytes.
template <ReaderConcept R>
struct DecodeStringSource {
  template <class Context>
  auto operator()(const ScalarView&, const Context& ctx,
                  std::string_view& output) const -> bool;
};

/// Format-owned specializations interpret their input, never reread a value.
/// Every branch retains owned std::string output, including no-op formats.
template <ReaderConcept R, Format Source>
struct UnescapeString {
  using default_conversion = UnescapeString;
  template <class Context>
  auto operator()(std::string input, const Context& ctx) const -> std::string;
};

}  // namespace hosq::ext

namespace hosq::decode::detail {

struct StringSourceImpl {
  using collect_scalar_step = StringSourceImpl;
  using storage_independent_step = StringSourceImpl;

  using view_step = StringSourceImpl;
  template <class Context>
  using input_type = hosq::detail::extension_input_t<
      ext::DecodeStringSource<
          typename std::remove_cvref_t<Context>::reader_type>,
      ScalarView>;

  template <class View, class Context>
  auto operator()(const View& view, const Context& ctx) const
      -> std::string_view;
};

template <Format Source>
struct UnescapeStringImpl {
  using collect_scalar_step = UnescapeStringImpl;
  using storage_independent_step = UnescapeStringImpl;

  template <class R>
  static constexpr bool passthrough =
      reader_traits_t<R>::format != Source && requires {
        requires std::same_as<
            typename ext::UnescapeString<R, Source>::default_conversion,
            ext::UnescapeString<R, Source>>;
      };

  template <class Context>
  auto operator()(std::string input, const Context& ctx) const -> std::string;
};

}  // namespace hosq::decode::detail

namespace hosq::decode {

/// Borrow the original string representation; its input must remain alive.
/// No escape conversion or ownership transfer happens at this step.
inline constexpr auto string_source = step<detail::StringSourceImpl>;

namespace detail {

/// Resolve a JSON string body into an owned string. Other formats pass through.
/// Use construct<std::string> to own a borrowed source before this step.
inline constexpr auto json_unescape =
    step<detail::UnescapeStringImpl<Format::json>>;
/// Resolve a TOML quoted literal, or pass through a bare key. Other formats
/// pass through. This step consumes and returns an owned string.
inline constexpr auto toml_unescape =
    step<detail::UnescapeStringImpl<Format::toml>>;
/// Resolve a YAML quoted, folded, or block scalar into an owned string. Other
/// formats pass through.
inline constexpr auto yaml_unescape =
    step<detail::UnescapeStringImpl<Format::yaml>>;

}  // namespace detail

}  // namespace hosq::decode

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::ext {

template <ReaderConcept R>
template <class Context>
auto DecodeStringSource<R>::operator()(const ScalarView&, const Context& ctx,
                                       std::string_view& output) const -> bool {
  if constexpr (requires {
                  ctx.reader().read_string_source(ctx.reader_state(), output);
                })
    return ctx.reader().read_string_source(ctx.reader_state(), output);
  else {
    ::hosq::detail::report_reader_error(
        ctx.reader(), ctx.reader_state(),
        {ErrorCode::unsupported_type,
         ctx.reader().current_token(ctx.reader_state()).offset,
         "this reader has no string source codec"});
    return false;
  }
}

template <ReaderConcept R, Format Source>
template <class Context>
auto UnescapeString<R, Source>::operator()(std::string input,
                                           const Context& ctx) const
    -> std::string {
  if constexpr (reader_traits_t<R>::format == Source)
    ::hosq::detail::report_reader_error(
        ctx.reader(), ctx.reader_state(),
        {ErrorCode::unsupported_type,
         ctx.reader().current_token(ctx.reader_state()).offset,
         "this reader has no codec for this string conversion"});
  return input;
}

}  // namespace hosq::ext

namespace hosq::decode::detail {

template <class View, class Context>
auto StringSourceImpl::operator()(const View& view, const Context& ctx) const
    -> std::string_view {
  std::string_view output;
  if (!::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()))
    (void)ext::DecodeStringSource<typename Context::reader_type>{}(view, ctx,
                                                                   output);
  return output;
}

template <Format Source>
template <class Context>
auto UnescapeStringImpl<Source>::operator()(std::string input,
                                            const Context& ctx) const
    -> std::string {
  if (::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()))
    return input;
  return ext::UnescapeString<typename Context::reader_type, Source>{}(
      std::move(input), ctx);
}

}  // namespace hosq::decode::detail
