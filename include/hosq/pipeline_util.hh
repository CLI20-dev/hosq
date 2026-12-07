#pragma once

#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>
#include <variant>

#include "hosq/pipeline.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

namespace detail {

template <class T>
struct ConstructFn;
template <class In, class Out, auto Fn>
struct ActionFn;
template <class In, class Out, auto Fn>
struct MutableActionFn;

struct NoopDecoder {
  template <class Input>
  using storage_type = std::monostate;

  template <class Context>
  constexpr auto operator()(Context&) const -> void;

  template <class Context>
  constexpr auto operator()(const Context&) const -> void;
};

struct NoopEncoder {
  template <class T, class Context>
  constexpr auto operator()(T&&, Context&) const -> void;

  template <class T, class Context>
  constexpr auto operator()(T&&, const Context&) const -> void;

  template <class T>
  constexpr auto operator()(T&&) const -> void;
};

}  // namespace detail

/// Constructs T from the previous input. A supported storage pair can construct
/// directly in that storage.
template <class T>
inline constexpr auto construct = step<detail::ConstructFn<T>>;

template <class In, class Out, auto Fn>
inline constexpr auto action = step<detail::ActionFn<In, Out, Fn>>;

template <class In, class Out, auto Fn>
inline constexpr auto mutable_action =
    step<detail::MutableActionFn<In, Out, Fn>>;

inline constexpr auto noop_decoder = step<detail::NoopDecoder>;

inline constexpr auto noop_encoder = step<detail::NoopEncoder>;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <class T>
struct ConstructFn {
  using storage_independent_step = ConstructFn;

  template <class Input>
    requires std::constructible_from<T, Input&&>
  HOSQ_ALWAYS_INLINE constexpr auto operator()(Input&& input) const -> T;
};

template <class In, class Out, auto Fn, template <class> class Qualify>
struct Action {
  using input_type = std::remove_cvref_t<In>;
  using output_type = std::remove_cvref_t<Out>;

  static_assert(!std::same_as<input_type, void>,
                "ActionFn<void, Out, Fn> must use the void specialization");

  template <class Context>
    requires requires(input_type in, Qualify<Context>& ctx) {
      { std::invoke(Fn, std::move(in), ctx) } -> std::same_as<output_type>;
    }
  [[nodiscard]]
  constexpr auto operator()(input_type input, Qualify<Context>& ctx) const
      -> output_type {
    return std::invoke(Fn, std::move(input), ctx);
  }

  [[nodiscard]]
  constexpr auto operator()(input_type input) const -> output_type
    requires requires(input_type in) {
      { std::invoke(Fn, std::move(in)) } -> std::same_as<output_type>;
    };
};

template <class Out, auto Fn, template <class> class Qualify>
struct Action<void, Out, Fn, Qualify> {
  using input_type = void;
  using output_type = std::remove_cvref_t<Out>;

  template <class Context>
    requires requires(Qualify<Context>& ctx) {
      { std::invoke(Fn, ctx) } -> std::same_as<output_type>;
    }
  [[nodiscard]]
  constexpr auto operator()(Qualify<Context>& ctx) const -> output_type {
    return std::invoke(Fn, ctx);
  }

  [[nodiscard]]
  constexpr auto operator()() const -> output_type
    requires requires {
      { std::invoke(Fn) } -> std::same_as<output_type>;
    };
};

template <class T>
using ReadOnly = const T;

template <class T>
using Writable = T;

template <class In, class Out, auto Fn>
struct ActionFn : Action<In, Out, Fn, ReadOnly> {};

template <class In, class Out, auto Fn>
struct MutableActionFn : Action<In, Out, Fn, Writable> {};

template <class T>
template <class Input>
  requires std::constructible_from<T, Input&&>
HOSQ_ALWAYS_INLINE constexpr auto ConstructFn<T>::operator()(Input&& input) const
    -> T {
  return T(std::forward<Input>(input));
}

template <class In, class Out, auto Fn, template <class> class Qualify>

constexpr auto Action<In, Out, Fn, Qualify>::operator()(input_type input) const
    -> output_type
  requires requires(input_type in) {
    { std::invoke(Fn, std::move(in)) } -> std::same_as<output_type>;
  }
{
  return std::invoke(Fn, std::move(input));
}

template <class Out, auto Fn, template <class> class Qualify>

constexpr auto Action<void, Out, Fn, Qualify>::operator()() const -> output_type
  requires requires {
    { std::invoke(Fn) } -> std::same_as<output_type>;
  }
{
  return std::invoke(Fn);
}

template <class Context>
constexpr auto NoopDecoder::operator()(Context&) const -> void {}

template <class Context>
constexpr auto NoopDecoder::operator()(const Context&) const -> void {}

template <class T, class Context>
constexpr auto NoopEncoder::operator()(T&&, Context&) const -> void {}

template <class T, class Context>
constexpr auto NoopEncoder::operator()(T&&, const Context&) const -> void {}

template <class T>
constexpr auto NoopEncoder::operator()(T&&) const -> void {}

}  // namespace hosq::detail
