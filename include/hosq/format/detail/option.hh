#pragma once

#include <cstddef>
#include <type_traits>

#include "hosq/frame_storage.hh"

namespace hosq::detail::option {

// A structural, immutable builder. Each format supplies its own defaults.
// Only fields supported by that format participate in overload resolution.
template <class Options>
struct ReaderSettings {
  Options options{};

  [[nodiscard]] constexpr auto check_utf8(bool on) const -> ReaderSettings {
    return set(&Options::check_utf8, on);
  }

  [[nodiscard]] constexpr auto max_depth(std::size_t depth) const -> ReaderSettings {
    return set(&Options::max_depth, depth);
  }

  [[nodiscard]] constexpr auto check_duplication(bool on) const -> ReaderSettings
    requires requires { options.check_duplication; }
  {
    return set(&Options::check_duplication, on);
  }

  [[nodiscard]] constexpr auto jit(bool on) const -> ReaderSettings
    requires requires { options.jit; }
  {
    return set(&Options::jit, on);
  }

  [[nodiscard]] constexpr auto frames(auto mode) const -> ReaderSettings
    requires requires(Options out) { out.frames = mode; }
  {
    return set(&Options::frames, mode);
  }

  [[nodiscard]] constexpr auto padding(auto mode) const -> ReaderSettings
    requires requires(Options out) { out.padding = mode; }
  {
    return set(&Options::padding, mode);
  }

  [[nodiscard]] constexpr auto whitespace(auto mode) const -> ReaderSettings
    requires requires(Options out) { out.whitespace = mode; }
  {
    return set(&Options::whitespace, mode);
  }

 private:
  template <class T>
  [[nodiscard]] constexpr auto set(T Options::* member, T value) const -> ReaderSettings {
    auto next = *this;
    next.options.*member = value;
    return next;
  }
};

template <class Options, auto Config>
consteval auto resolve_options() -> Options {
  using T = std::remove_cv_t<decltype(Config)>;
  if constexpr (std::is_same_v<T, Options>)
    return Config;
  else if constexpr (std::is_same_v<T, ReaderSettings<Options>>)
    return Config.options;
  else if constexpr (std::is_integral_v<T>) {
    static_assert(!std::is_same_v<T, bool> && Config >= 0);
    Options options{};
    options.max_depth = static_cast<std::size_t>(Config);
    return options;
  } else {
    static_assert(std::is_same_v<T, Options>, "use the options for this format");
  }
}

// Keep Reader<Depth, Storage> equivalent to its named configuration.
template <class Options, auto Config, FrameStorage Storage>
consteval auto binary_options() -> Options {
  auto options = resolve_options<Options, Config>();
  if constexpr (std::is_integral_v<decltype(Config)>)
    options.frames = Storage;
  else
    static_assert(Storage == FrameStorage::dynamic, "use one options object");
  return options;
}

}  // namespace hosq::detail::option
