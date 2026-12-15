#pragma once

#include <cstddef>
#include <type_traits>

namespace hosq::detail::option {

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

template <std::size_t Depth>
inline constexpr auto max_depth = Overrides<DepthSetting<Depth>>{};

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

}  // namespace hosq::detail::option
