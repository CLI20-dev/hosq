#pragma once

#include <cstddef>
#include <cstdint>

#include "hosq/detail/conversion/wire_integer.hh"
#include "hosq/dom.hh"

namespace hosq::detail {

// Both binary readers use a one-byte tag followed by big-endian payloads.
// Reserve only when at least one byte per element remains. The caller resumes
// its normal decoder at the first different tag, including nested values.
template <unsigned Float64Tag, unsigned Uint32Tag>
inline auto append_number_run(DomNodeVector& nodes, const unsigned char*& p,
                              const unsigned char* end, std::uint32_t count)
    -> std::uint32_t {
  const auto remaining = static_cast<std::size_t>(end - p);
  const auto base = nodes.size();
  if (count > remaining || count >= kDomNullIdx - base) return 0;
  nodes.reserve(base + count);
  if (count < 16) return 0;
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
  return 0;
}

}  // namespace hosq::detail
