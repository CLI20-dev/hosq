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
