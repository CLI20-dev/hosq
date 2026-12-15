#pragma once

#include <cstddef>
#include <type_traits>

#include "hosq/format/detail/option.hh"
#include "hosq/frame_storage.hh"

namespace hosq::detail::option {

// With check_utf8 disabled the caller guarantees valid UTF-8 text.
// Binary payloads remain opaque, and lengths and syntax are always checked.
// Map key checks apply to decoded keys during DOM capture.
struct MapOptions {
  bool check_duplication = false;
  std::size_t max_depth = 64;
  bool check_utf8 = true;
};

struct BinaryOptions {
  bool check_duplication = false;
  std::size_t max_depth = 64;
  FrameStorage frames = FrameStorage::dynamic;
  bool check_utf8 = true;
};

struct TextOptions {
  std::size_t max_depth = 64;
  bool check_utf8 = true;
};

enum class MapFeature { check_duplication, check_utf8 };
inline constexpr auto check_utf8 = MapFeature::check_utf8;
inline constexpr auto check_duplication = MapFeature::check_duplication;

template <MapFeature Flag, bool On>
struct MapToggle {
  template <class Options>
  static constexpr void apply(Options& out) {
    if constexpr (Flag == check_utf8)
      out.check_utf8 = On;
    else
      out.check_duplication = On;
  }
};

template <FrameStorage Storage>
struct FrameSetting {
  static constexpr void apply(BinaryOptions& out) { out.frames = Storage; }
};

// NOLINTBEGIN(modernize-avoid-c-style-cast)
template <MapFeature Flag>
inline constexpr auto enable = Overrides<MapToggle<Flag, true>>{};
template <MapFeature Flag>
inline constexpr auto disable = Overrides<MapToggle<Flag, false>>{};
template <FrameStorage Storage>
inline constexpr auto frames = Overrides<FrameSetting<Storage>>{};

// NOLINTEND(modernize-avoid-c-style-cast)

template <class Options, class... Settings>
  requires(std::is_same_v<Options, TextOptions> ||
           std::is_same_v<Options, MapOptions> ||
           std::is_same_v<Options, BinaryOptions>)
constexpr auto operator|(Options base, Overrides<Settings...> changes) {
  changes.apply(base);
  return base;
}

// Keep Reader<Depth, Storage> equivalent to its named configuration.
template <auto Config, FrameStorage Storage>
consteval auto binary_options() -> BinaryOptions {
  auto options = resolve_options<BinaryOptions, Config>();
  if constexpr (std::is_integral_v<decltype(Config)>)
    options.frames = Storage;
  else
    static_assert(Storage == FrameStorage::dynamic, "use one options object");
  return options;
}

}  // namespace hosq::detail::option
