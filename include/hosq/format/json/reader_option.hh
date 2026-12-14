#pragma once

#include <cstddef>
#include <cstdint>

#include "hosq/format/json/option.hh"
#include "hosq/frame_storage.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::json {

// The caller guarantees this many readable zero bytes after the input.
enum class InputPadding : std::uint8_t {
  none = 0,
  zero_padded_4 = 4,
  zero_padded_8 = 8
};

// A performance hint only. All modes accept the same JSON whitespace.
enum class WhitespaceMode : std::uint8_t { Pretty, Compact, Auto };

// The build and platform must also support JIT. Duplicate checking covers
// decoded keys in every object and needs dynamic storage for arbitrary keys.
struct ReaderOptions {
  bool jit = true;
  bool check_duplication = false;
  std::size_t max_depth = 128;
  InputPadding padding = InputPadding::none;
  WhitespaceMode whitespace = WhitespaceMode::Auto;
  FrameStorage frames = FrameStorage::dynamic;
  // Disable only when the caller guarantees the input encoding.
  // Escapes, surrogate pairs and control characters still follow JSON syntax.
  bool check_utf8 = true;
};

namespace detail {

template <auto Member, auto Value>
struct ReaderSetting {
  static constexpr void apply(ReaderOptions& out) { out.*Member = Value; }
};

}  // namespace detail

// Clang-tidy 23 diagnoses enum template arguments as casts on instantiation.
// NOLINTBEGIN(modernize-avoid-c-style-cast)
template <InputPadding Padding>
inline constexpr auto padding =
    detail::Overrides<detail::ReaderSetting<&ReaderOptions::padding, Padding>>{};

template <WhitespaceMode Mode>
inline constexpr auto whitespace =
    detail::Overrides<detail::ReaderSetting<&ReaderOptions::whitespace, Mode>>{};

template <FrameStorage Storage>
inline constexpr auto frames =
    detail::Overrides<detail::ReaderSetting<&ReaderOptions::frames, Storage>>{};

// NOLINTEND(modernize-avoid-c-style-cast)

/*******************************************************************************
 * Implementation
 ******************************************************************************/

template <class... Settings>
constexpr auto operator|(ReaderOptions base,
                         detail::Overrides<Settings...> changes) {
  changes.apply(base);
  return base;
}

}  // namespace hosq::json
