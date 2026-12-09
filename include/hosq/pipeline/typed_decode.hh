#pragma once

#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "hosq/detail/compiler.hh"
#include "hosq/detail/input_view.hh"
#include "hosq/error.hh"
#include "hosq/pipeline.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/value_types.hh"
#include "hosq/view.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::decode::detail {

template <class Context>
void typed_error(const Context& ctx, ErrorCode code, std::string_view why);

template <class T>
auto lossless_float(double value, T& out) -> bool;

template <class T, bool Floating>
struct TypedNumberImpl;

template <class Value>
struct ScalarCodecImpl {
  using collect_scalar_step =
      std::conditional_t<std::is_fundamental_v<Value>, ScalarCodecImpl, void>;
  using storage_independent_step = ScalarCodecImpl;
  using view_step = ScalarCodecImpl;
  template <class Context>
  using input_type = hosq::detail::extension_input_t<
      ext::DecodeSemanticScalar<
          typename std::remove_cvref_t<Context>::reader_type>,
      ScalarView>;

  template <class View, class Context>
  auto operator()(const View& view, const Context& ctx) const -> Value;
};

using NullImpl = ScalarCodecImpl<std::nullptr_t>;
using BytesImpl = ScalarCodecImpl<BytesValue>;
using TypedBooleanImpl = ScalarCodecImpl<bool>;

}  // namespace hosq::decode::detail

namespace hosq::decode {

template <std::signed_integral T = std::int64_t>
inline constexpr auto integer = step<detail::TypedNumberImpl<T, false>>;
template <std::unsigned_integral T = std::uint64_t>
  requires(!std::same_as<T, bool>)
inline constexpr auto unsigned_integer = step<detail::TypedNumberImpl<T, false>>;
/// Floating inputs are decoded as binary64; narrowing must preserve their
/// binary value and signed zero. NaN payload bits are not preserved.
template <std::floating_point T = double>
inline constexpr auto floating = step<detail::TypedNumberImpl<T, true>>;
inline constexpr auto null = step<detail::NullImpl>;
inline constexpr auto bytes = step<detail::BytesImpl>;
inline constexpr auto typed_boolean = step<detail::TypedBooleanImpl>;

}  // namespace hosq::decode

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::decode::detail {

template <class T, bool Floating>
struct TypedNumberImpl {
  using collect_scalar_step = TypedNumberImpl;
  using storage_independent_step = TypedNumberImpl;
  using view_step = TypedNumberImpl;
  template <class Context>
  using input_type = hosq::detail::extension_input_t<
      ext::DecodeSemanticScalar<
          typename std::remove_cvref_t<Context>::reader_type>,
      ScalarView>;

  template <class View, class Context>
  [[nodiscard]] auto decode_semantic(const View& view, const Context& ctx) const
      -> T {
    if constexpr (!std::same_as<View, ScalarView>) {
      return decode_semantic(view.materialize(ctx), ctx);
    } else {
      T out{};
      if (::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()))
        return out;
      // A codec may give binary64 a wider literal grammar than float.
      // Preserve that contract even when the native input view is disabled.
      using Codec = ext::DecodeSemanticScalar<typename Context::reader_type>;
      if constexpr (!::hosq::detail::use_fast_paths && Floating &&
                    std::same_as<T, double> &&
                    requires { Codec{}.decode_binary64(view, ctx, out); }) {
        if (Codec{}.decode_binary64(view, ctx, out)) return out;
      }
      SemanticNumber number;
      number.requested = Floating ? SemanticNumber::Category::floating
                                  : SemanticNumber::Category::integer;
      if (!ext::DecodeSemanticScalar<typename Context::reader_type>{}(view, ctx,
                                                                      number))
        return out;
      bool category = false, fits = false;
      auto convert = [&](auto value) -> void {
        using V = decltype(value);
        if constexpr (Floating && std::same_as<V, double>) {
          category = true;
          fits = lossless_float(value, out);
        } else if constexpr (!Floating && (std::same_as<V, std::int64_t> ||
                                           std::same_as<V, std::uint64_t>)) {
          category = true;
          fits = std::in_range<T>(value);
          if constexpr (std::unsigned_integral<T>)
            fits = fits && !number.negative_integer;
          if (fits) out = static_cast<T>(value);
        }
      };
      if constexpr (!::hosq::detail::use_fast_paths) {
        std::visit(convert, number.value);
      } else if constexpr (Floating) {
        if (const auto* value = std::get_if<double>(&number.value))
          convert(*value);
      } else {
        if (const auto* signed_value = std::get_if<std::int64_t>(&number.value))
          convert(*signed_value);
        else if (const auto* unsigned_value =
                     std::get_if<std::uint64_t>(&number.value))
          convert(*unsigned_value);
      }
      if (!category)
        typed_error(ctx, ErrorCode::type_mismatch,
                    Floating ? "expected floating-point category"
                             : "expected integer category");
      else if (!fits)
        typed_error(ctx, ErrorCode::out_of_range,
                    "numeric conversion would lose range or precision");
      return out;
    }
  }

  template <class View, class Context>
  auto operator()(const View& view, const Context& ctx) const -> T {
    if constexpr (::hosq::detail::use_fast_paths && requires(T& out) {
                    ext::DecodeSemanticScalar<typename Context::reader_type>{}
                        .template decode_typed_number<T, Floating>(view, ctx,
                                                                   out);
                  }) {
      T out{};
      if (ext::DecodeSemanticScalar<typename Context::reader_type>{}
              .template decode_typed_number<T, Floating>(view, ctx, out))
          [[likely]]
        return out;
    }
    return decode_semantic(view, ctx);
  }
};

template <class Context>
void typed_error(const Context& ctx, ErrorCode code, std::string_view why) {
  ::hosq::detail::report_reader_error(
      ctx.reader(), ctx.reader_state(),
      {code, ctx.reader().current_token(ctx.reader_state()).offset, why});
}

template <class T>
auto lossless_float(double value, T& out) -> bool {
  if (std::isnan(value)) {
    out = static_cast<T>(value);
    return true;
  }
  if (std::isinf(value)) {
    if constexpr (std::numeric_limits<T>::has_infinity) {
      out = static_cast<T>(value);
      return true;
    }
    return false;
  }
  if (static_cast<long double>(value) > std::numeric_limits<T>::max() ||
      static_cast<long double>(value) < -std::numeric_limits<T>::max())
    return false;
  const T narrowed = static_cast<T>(value);
  if (static_cast<double>(narrowed) != value ||
      (value == 0 && std::signbit(narrowed) != std::signbit(value)))
    return false;
  out = narrowed;
  return true;
}

template <class Value>
template <class View, class Context>
auto ScalarCodecImpl<Value>::operator()(const View& view,
                                        const Context& ctx) const -> Value {
  Value output{};
  if (!::hosq::detail::reader_error(ctx.reader(), ctx.reader_state()))
    (void)ext::DecodeSemanticScalar<typename Context::reader_type>{}(view, ctx,
                                                                     output);
  return output;
}

}  // namespace hosq::decode::detail
