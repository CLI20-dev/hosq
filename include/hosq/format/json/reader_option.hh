#pragma once

#include <cstddef>
#include <cstdint>

#include "hosq/format/detail/option.hh"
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

using ParseOption = ::hosq::detail::option::ReaderSettings<ReaderOptions>;

}  // namespace hosq::json
