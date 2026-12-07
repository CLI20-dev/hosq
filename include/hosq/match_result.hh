#pragma once

#include <optional>
#include <type_traits>
#include <utility>

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {
namespace match::detail {

template <auto>
struct LiteralMatchImpl;

template <auto>
struct PredicateImpl;

}  // namespace match::detail

namespace decode::detail {

template <class, bool>
struct CollectCompletion;

template <auto...>
struct EachImpl;

}  // namespace decode::detail

/// Candidate control result produced only by library matching operations.
/// A mismatch carries no payload; successful payloads remain owned and movable.
template <class T>
struct MatchResult {
  using value_type = std::remove_cvref_t<T>;

  [[nodiscard]] constexpr auto matched() const -> bool;

  // value() exposes std::optional's checked accessor, including
  // bad_optional_access. NOLINTBEGIN(bugprone-unchecked-optional-access)
  [[nodiscard]] constexpr auto value() & -> value_type&;

  [[nodiscard]] constexpr auto value() const& -> const value_type&;

  [[nodiscard]] constexpr auto value() && -> value_type&&;

  // NOLINTEND(bugprone-unchecked-optional-access)

  explicit constexpr operator bool() const;

  constexpr auto operator*() & -> value_type&;

  constexpr auto operator*() const& -> const value_type&;

  constexpr auto operator*() && -> value_type&&;

 private:
  constexpr MatchResult(bool matched, value_type value);

  explicit constexpr MatchResult(std::nullopt_t);

  template <auto... Fns>
    requires(sizeof...(Fns) > 0)
  friend struct Pipeline;
  template <auto>
  friend struct match::detail::LiteralMatchImpl;
  template <auto>
  friend struct match::detail::PredicateImpl;
  template <auto...>
  friend struct decode::detail::EachImpl;

  template <class, bool>
  friend struct decode::detail::CollectCompletion;

  std::optional<value_type> value_;
};

template <>
struct MatchResult<void> {
  using value_type = void;

  [[nodiscard]] constexpr auto matched() const -> bool;

  explicit constexpr operator bool() const;

 private:
  explicit constexpr MatchResult(bool matched);

  explicit constexpr MatchResult(std::nullopt_t);

  template <auto... Fns>
    requires(sizeof...(Fns) > 0)
  friend struct Pipeline;
  template <auto>
  friend struct match::detail::LiteralMatchImpl;
  template <auto>
  friend struct match::detail::PredicateImpl;
  template <auto...>
  friend struct decode::detail::EachImpl;

  bool matched_;
};

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {

template <class T>
constexpr auto MatchResult<T>::matched() const -> bool {
  return value_.has_value();
}

template <class T>
constexpr auto MatchResult<T>::value() & -> value_type& {
  return value_.value();
}

template <class T>
constexpr auto MatchResult<T>::value() const& -> const value_type& {
  return value_.value();
}

template <class T>
constexpr auto MatchResult<T>::value() && -> value_type&& {
  return std::move(value_).value();
}

template <class T>
constexpr MatchResult<T>::operator bool() const {
  return matched();
}

template <class T>
constexpr auto MatchResult<T>::operator*() & -> value_type& {
  return value();
}

template <class T>
constexpr auto MatchResult<T>::operator*() const& -> const value_type& {
  return value();
}

template <class T>
constexpr auto MatchResult<T>::operator*() && -> value_type&& {
  return std::move(*this).value();
}

template <class T>
constexpr MatchResult<T>::MatchResult(bool matched, value_type value) {
  if (matched) value_.emplace(std::move(value));
}

template <class T>
constexpr MatchResult<T>::MatchResult(std::nullopt_t) : value_(std::nullopt) {}

constexpr auto MatchResult<void>::matched() const -> bool { return matched_; }

constexpr MatchResult<void>::operator bool() const { return matched_; }

constexpr MatchResult<void>::MatchResult(bool matched) : matched_(matched) {}

constexpr MatchResult<void>::MatchResult(std::nullopt_t) : matched_(false) {}

}  // namespace hosq
