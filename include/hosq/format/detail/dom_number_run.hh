#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "hosq/detail/conversion/wire_integer.hh"
#include "hosq/dom.hh"

namespace hosq::detail {

// A zero width sends the tag to the full decoder. Width includes the tag.
// The immediate covers signed one-byte integers. Other payloads are unsigned
// big-endian integers or the unmodified bits of a double.
struct ScalarTag {
  DomKind kind;
  std::uint8_t aux;
  std::uint8_t width;
  std::int8_t immediate;

  // The caller has checked the tag plus eight readable bytes. One-byte
  // values ignore the load, with a masked shift to avoid shifting by 64.
  auto bits(const unsigned char* payload) const noexcept -> std::uint64_t {
    const auto word = wire_integer::load<std::uint64_t>(payload, false);
    const unsigned shift = (8u * (9u - width)) & 63u;
    return width == 1 ? static_cast<std::uint64_t>(immediate) : word >> shift;
  }
};

// Mask away bytes after a short key, which may contain non-ASCII tags.
// Called with p at the tag and at least one byte left.
inline auto short_ascii_key(const unsigned char* p, const unsigned char* end,
                            unsigned length) noexcept -> bool {
  if (length == 0 || length > 8 || end - p < 9) return false;
  const auto word = wire_integer::load<std::uint64_t>(p + 1, false);
  return (word & (0x8080808080808080ULL << (64 - 8 * length))) == 0;
}

// Once a short key is validated, a fixed-width scalar can commit both
// nodes together. Leave the cursor and node count unchanged on a miss.
inline auto append_scalar_pair(DomNodeVector& nodes, const unsigned char*& p,
                               const unsigned char* end,
                               const std::array<ScalarTag, 256>& specs,
                               std::uint64_t offset, unsigned length,
                               std::uint32_t& last) -> bool {
  if (end - p < 9 || nodes.capacity() - nodes.size() < 2) return false;
  const auto tag = specs[*p];
  if (!tag.width) return false;
  const auto key = static_cast<std::uint32_t>(nodes.size());
  last = key + 1;
  nodes[key] = DomNode::leaf(DomKind::String, 0, last, length, offset);
  nodes[last] = DomNode::leaf(tag.kind, tag.aux, key + 2, 0, tag.bits(p + 1));
  nodes.set_size_unchecked(key + 2);
  p += tag.width;
  return true;
}

// Both binary readers use a one-byte tag followed by big-endian payloads.
// Reserve only when at least one byte per element remains. The caller resumes
// its normal decoder at the first different tag, including nested values.
template <unsigned Float64Tag, unsigned Uint32Tag, class SmallInteger>
inline auto append_number_run(DomNodeVector& nodes, const unsigned char*& p,
                              const unsigned char* end, std::uint32_t count,
                              SmallInteger small_integer) -> std::uint32_t {
  const auto remaining = static_cast<std::size_t>(end - p);
  const auto base = nodes.size();
  if (count > remaining || count >= kDomNullIdx - base) return 0;
  nodes.reserve(base + count);
  if (count < 2) return 0;
  auto read = [&]<unsigned Tag, class UInt, DomKind Kind>() -> std::uint32_t {
    constexpr std::size_t stride = sizeof(UInt) + 1;
    if (count > remaining / stride) return 0;
    auto* dst = nodes.data() + base;
    std::uint32_t i = 0;
    for (; i < count && *p == Tag; ++i, p += stride) {
      const auto value = wire_integer::load<UInt>(p + 1, false);
      dst[i] = DomNode::leaf(Kind, 0, static_cast<std::uint32_t>(base + i + 1),
                             0, value);
    }
    // No initialization pass over unused slots. Only publish written leaves.
    nodes.set_size_unchecked(static_cast<std::uint32_t>(base + i));
    return i;
  };
  if (*p == Float64Tag)
    return read
        .template operator()<Float64Tag, std::uint64_t, DomKind::Double>();
  if (*p == Uint32Tag)
    return read.template operator()<Uint32Tag, std::uint32_t, DomKind::Int64>();
  auto* dst = nodes.data() + base;
  std::uint32_t i = 0;
  for (; i < count; ++i, ++p) {
    const auto b = *p;
    std::int64_t v{};
    if (!small_integer(b, v)) break;
    dst[i] = DomNode::leaf(DomKind::Int64, 0,
                           static_cast<std::uint32_t>(base + i + 1), 0,
                           static_cast<std::uint64_t>(v));
  }
  nodes.set_size_unchecked(static_cast<std::uint32_t>(base + i));
  return i;
}

}  // namespace hosq::detail
