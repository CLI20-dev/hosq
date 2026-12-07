#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include "hosq/bytes_view.hh"
#include "hosq/detail/compiler.hh"
#include "hosq/error.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

enum class TokenType : std::uint8_t {
  ObjectBegin,
  ObjectEnd,
  ArrayBegin,
  ArrayEnd,
  Scalar,
  End,
  Error,
};

enum class JsonTokenContext : std::uint8_t {
  none = 0,
  string,   // "foo"
  literal,  // number / true / false / null
};

inline constexpr std::size_t unresolved_length =
    std::numeric_limits<std::size_t>::max();

struct Token {
  size_t offset;
  mutable size_t length;
  TokenType type;
  std::uint8_t context;
};

namespace ext {

// Execute a decoding scope with a concrete Reader. A specialization may select
// another Reader sharing the same state; selection happens outside its pipeline.
template <class R>
struct ReaderDispatch {
  template <class State, class Function>
  HOSQ_ALWAYS_INLINE auto operator()(R& reader, State&,
                                     Function&& function) const
      -> decltype(auto);
};

}  // namespace ext

template <class State>
concept ReaderStateConcept = requires(
    State& state, const std::decay_t<decltype(state.checkpoint())>& saved) {
  { state.rollback(saved) } -> std::same_as<void>;
};

template <class T>
concept ReaderConcept = requires(      //
    T& r,                              //
    const T& cr,                       //
    typename T::state_type& s,         //
    const typename T::state_type& cs,  //
    Error er,                          //
    typename T::input_type in          //
) {
  typename T::state_type;
  typename T::input_type;
  requires ReaderStateConcept<typename T::state_type>;

  { r.reset(s, in) } -> std::same_as<void>;
  { r.next_token(s) } -> std::same_as<bool>;

  { cr.report_error(cs, er) } -> std::same_as<void>;
  { cr.error(cs) } -> std::same_as<Error>;
  { cr.current_token(cs) } -> std::same_as<const Token&>;
  { cr.input(cs) } -> std::same_as<BytesView>;
};

namespace detail {

// Built-in readers specialize this internal access. Original custom Reader
// protocols remain accepted and use the public error as a compatibility path.
template <class R>
struct ReaderErrorAccess {
  template <class State>
  static auto get(const R& reader, const State& state) -> ErrorState;

  template <class State>
  static void report(const R& reader, const State& state, ErrorInfo error);
};

template <class R, class State>
HOSQ_ALWAYS_INLINE auto reader_error(const R& reader, const State& state)
    -> ErrorState;

// Report diagnostics only on the failure path, outside hot decoding code.
template <class R, class State>
HOSQ_COLD_NOINLINE void report_reader_error(const R& reader, const State& state,
                                            ErrorInfo error);

template <class R, class State>
auto fail_reader(const R& reader, const State& state, ErrorInfo error)
    -> ErrorState;

}  // namespace detail

// Static traversal hints. They describe the caller's operation, not a promise
// that untrusted input has the expected type. Readers must retain validation.
enum class Expect : std::uint8_t {
  value,
  member_value,
  next_member_or_end,
  next_element_or_end,
  document_end,
};

// Proven cursor positions, unlike advisory Expect hints. Use only immediately
// after reset or a key operation that cannot advance to another token.
enum class ReadPosition : std::uint8_t { value, member_value };

namespace detail {

template <auto... Hints, class R, class State>
  requires((sizeof...(Hints) != 0 &&
            requires(R& r, State& s) {
              { r.template next_token_impl<Hints...>(s) } -> std::same_as<bool>;
            }) ||
           requires(R& r, State& s) {
             { r.next_token_impl(s) } -> std::same_as<bool>;
           })
HOSQ_ALWAYS_INLINE constexpr auto reader_next_impl(
    R& reader, State& state) noexcept([]() -> auto {
  if constexpr (sizeof...(Hints) != 0 && requires(R & r, State & s) {
                  {
                    r.template next_token_impl<Hints...>(s)
                  } -> std::same_as<bool>;
                }) {
    return noexcept(std::declval<R&>().template next_token_impl<Hints...>(
        std::declval<State&>()));
  } else {
    return noexcept(std::declval<R&>().next_token_impl(std::declval<State&>()));
  }
}()) -> bool {
  if constexpr (sizeof...(Hints) != 0 && requires {
                  {
                    reader.template next_token_impl<Hints...>(state)
                  } -> std::same_as<bool>;
                }) {
    return reader.template next_token_impl<Hints...>(state);
  } else {
    return reader.next_token_impl(state);
  }
}

}  // namespace detail

// Optional adapter: a Reader only needs next_token_impl(state). Specializations
// can accept their own static hint vocabulary; unsupported packs fall back.
// No state, virtual dispatch, or mandatory change to ReaderConcept is involved.
// Readers can be user-defined aggregates initialized with {}. Their empty CRTP
// base must support aggregate initialization by their callers.
template <class Derived>
// NOLINTNEXTLINE(bugprone-crtp-constructor-accessibility)
struct ReaderBase {
  // Available only when the derived Reader supports the fused operation.
  template <class T, bool Into = false, class State>
    requires requires(const Derived& r, State& s, T& value) {
      { r.template read_number_impl<T, Into>(s, value) } -> std::same_as<bool>;
    }
  HOSQ_ALWAYS_INLINE constexpr auto read_number(State& state, T& value) const
      noexcept(noexcept(std::declval<const Derived&>()
                            .template read_number_impl<T, Into>(state, value)))
          -> bool;

  template <auto... Hints, class State>
    requires requires(Derived& r, State& s) {
      detail::reader_next_impl<Hints...>(r, s);
    }
  HOSQ_ALWAYS_INLINE constexpr auto next_token(State& state) noexcept(noexcept(
      detail::reader_next_impl<Hints...>(std::declval<Derived&>(), state)))
      -> bool;

  template <auto... Hints, class State>
    requires requires(const Derived& r, State& s) {
      detail::reader_next_impl<Hints...>(r, s);
    }
  HOSQ_ALWAYS_INLINE constexpr auto next_token(State& state) const
      noexcept(noexcept(detail::reader_next_impl<Hints...>(
          std::declval<const Derived&>(), state))) -> bool;
};

// Keep readers implementing the original protocol usable without inheritance.
template <auto... Hints, class R, class State>
HOSQ_ALWAYS_INLINE constexpr auto next_token(R& reader, State& state) noexcept(
    []() -> auto {
      if constexpr (requires(R& r, State& s) {
                      {
                        r.template next_token<Hints...>(s)
                      } -> std::same_as<bool>;
                    }) {
        return noexcept(std::declval<R&>().template next_token<Hints...>(
            std::declval<State&>()));
      } else {
        return noexcept(std::declval<R&>().next_token(std::declval<State&>()));
      }
    }()) -> bool {
  if constexpr (requires {
                  {
                    reader.template next_token<Hints...>(state)
                  } -> std::same_as<bool>;
                }) {
    return reader.template next_token<Hints...>(state);
  } else {
    return reader.next_token(state);
  }
}

enum class Format : std::uint8_t {
  unknown,
  json,
  bson,
  msgpack,
  toml,
  yaml,
  cbor,
  flexbuffers,
  cli,
};

template <class R>
struct ReaderTraits {
  static constexpr Format format = Format::unknown;
  static constexpr bool is_binary_format = false;
};

template <class R>
using reader_traits_t = ReaderTraits<std::remove_cvref_t<R>>;

namespace detail {

template <class R>
struct DiagnosticReplayReader {
  using type = R;

  static auto next_token(R& reader, typename R::state_type& state) -> bool;
};

template <class R>
using diagnostic_replay_reader_t =
    typename DiagnosticReplayReader<std::remove_cvref_t<R>>::type;

}  // namespace detail

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::ext {

template <class R>
template <class State, class Function>
HOSQ_ALWAYS_INLINE auto ReaderDispatch<R>::operator()(R& reader, State&,
                                                      Function&& function) const
    -> decltype(auto) {
  return std::forward<Function>(function)(&reader);
}

}  // namespace hosq::ext

namespace hosq::detail {

template <class R>
template <class State>
auto ReaderErrorAccess<R>::get(const R& reader, const State& state)
    -> ErrorState {
  return {reader.error(state).code};
}

template <class R>
template <class State>
void ReaderErrorAccess<R>::report(const R& reader, const State& state,
                                  ErrorInfo error) {
  reader.report_error(state, static_cast<hosq::Error>(error));
}

template <class R, class State>
HOSQ_ALWAYS_INLINE auto reader_error(const R& reader, const State& state)
    -> ErrorState {
  return ReaderErrorAccess<std::remove_cvref_t<R>>::get(reader, state);
}

template <class R, class State>
HOSQ_COLD_NOINLINE void report_reader_error(const R& reader, const State& state,
                                            ErrorInfo error) {
  ReaderErrorAccess<std::remove_cvref_t<R>>::report(reader, state, error);
}

template <class R, class State>
auto fail_reader(const R& reader, const State& state, ErrorInfo error)
    -> ErrorState {
  report_reader_error(reader, state, error);
  return reader_error(reader, state);
}

}  // namespace hosq::detail

namespace hosq {

template <class Derived>
template <class T, bool Into, class State>
  requires requires(const Derived& r, State& s, T& value) {
    { r.template read_number_impl<T, Into>(s, value) } -> std::same_as<bool>;
  }
HOSQ_ALWAYS_INLINE constexpr auto ReaderBase<Derived>::read_number(
    State& state, T& value) const
    noexcept(noexcept(std::declval<const Derived&>()
                          .template read_number_impl<T, Into>(state, value)))
        -> bool {
  return static_cast<const Derived&>(*this).template read_number_impl<T, Into>(
      state, value);
}

template <class Derived>
template <auto... Hints, class State>
  requires requires(Derived& r, State& s) {
    detail::reader_next_impl<Hints...>(r, s);
  }
HOSQ_ALWAYS_INLINE constexpr auto
ReaderBase<Derived>::next_token(State& state) noexcept(noexcept(
    detail::reader_next_impl<Hints...>(std::declval<Derived&>(), state)))
    -> bool {
  return detail::reader_next_impl<Hints...>(static_cast<Derived&>(*this), state);
}

template <class Derived>
template <auto... Hints, class State>
  requires requires(const Derived& r, State& s) {
    detail::reader_next_impl<Hints...>(r, s);
  }
HOSQ_ALWAYS_INLINE constexpr auto ReaderBase<Derived>::next_token(State& state)
    const noexcept(noexcept(detail::reader_next_impl<Hints...>(
        std::declval<const Derived&>(), state))) -> bool {
  return detail::reader_next_impl<Hints...>(static_cast<const Derived&>(*this),
                                            state);
}

}  // namespace hosq

namespace hosq::detail {

template <class R>
inline auto DiagnosticReplayReader<R>::next_token(R& reader,
                                                  typename R::state_type& state)
    -> bool {
  return reader.next_token(state);
}

}  // namespace hosq::detail
