#pragma once

#include <cstddef>
#include <type_traits>

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::json {

enum class Feature { jit, check_duplication };
inline constexpr auto jit = Feature::jit;
inline constexpr auto check_duplication = Feature::check_duplication;

namespace detail {

template <Feature Flag, bool On>
struct Toggle {
  template <class Options>
  static constexpr void apply(Options& out) {
    if constexpr (Flag == Feature::jit)
      out.jit = On;
    else if constexpr (Flag == Feature::check_duplication) {
      static_assert(
          requires { out.check_duplication; },
          "duplicate checks are a JSON reader option");
      out.check_duplication = On;
    }
  }
};

template <std::size_t Depth>
struct DepthSetting {
  template <class Options>
  static constexpr void apply(Options& out) {
    out.max_depth = Depth;
  }
};

// Compose only the explicitly specified settings. Resolve defaults once,
// when applying the list to an options object.
template <class... Settings>
struct Overrides {
  template <class Options>
  constexpr void apply(Options& out) const {
    (Settings::apply(out), ...);
  }
};

}  // namespace detail

// Clang-tidy 23 diagnoses enum template arguments as casts on instantiation.
// NOLINTBEGIN(modernize-avoid-c-style-cast)
template <Feature Flag>
inline constexpr auto enable = detail::Overrides<detail::Toggle<Flag, true>>{};

template <Feature Flag>
inline constexpr auto disable = detail::Overrides<detail::Toggle<Flag, false>>{};
// NOLINTEND(modernize-avoid-c-style-cast)

template <std::size_t Depth>
inline constexpr auto max_depth =
    detail::Overrides<detail::DepthSetting<Depth>>{};

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace detail {

template <class... A, class... B>
constexpr auto operator|(Overrides<A...>, Overrides<B...>) {
  return Overrides<A..., B...>{};
}

template <class Options, auto Config>
consteval auto resolve_options() -> Options {
  using T = std::remove_cv_t<decltype(Config)>;
  if constexpr (std::is_same_v<T, Options>)
    return Config;
  else if constexpr (std::is_integral_v<T>) {
    static_assert(!std::is_same_v<T, bool> && Config >= 0);
    return Options{} | max_depth<static_cast<std::size_t>(Config)>;
  } else
    return Options{} | Config;
}

}  // namespace detail

}  // namespace hosq::json
