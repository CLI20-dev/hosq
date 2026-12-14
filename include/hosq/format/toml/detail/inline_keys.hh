#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>

#include "hosq/mapping_value.hh"

namespace hosq::toml::fast_doc_detail {

// Direct string-map paths bypass the normal TOML table checks. Only
// inspect complete entries so views remain valid while probing the table.
template <class Text>
inline auto distinct_inline_keys(const MappingValue<Text, Text>& map) -> bool {
  const auto& entries = map.entries();
  std::size_t i = 1;
  while (i < entries.size() && entries[i - 1].first < entries[i].first) ++i;
  if (i >= entries.size()) return true;
  if (entries[i - 1].first == entries[i].first) return false;
  if (entries.size() <= 16) {
    for (; i < entries.size(); ++i)
      for (std::size_t j = 0; j < i; ++j)
        if (entries[j].first == entries[i].first) return false;
    return true;
  }
  if (entries.size() <= 128) {
    // Zero is empty. A slot holds a one-based index, never a fingerprint.
    std::array<std::uint8_t, 256> slots{};
    for (std::size_t j = 0; j < entries.size(); ++j) {
      const auto& key = entries[j].first;
      auto slot = std::hash<std::string_view>{}(key) % slots.size();
      while (slots[slot]) {
        if (entries[slots[slot] - 1].first == key) return false;
        slot = (slot + 1) % slots.size();
      }
      slots[slot] = static_cast<std::uint8_t>(j + 1);
    }
    return true;
  }
  std::unordered_set<std::string_view> keys;
  keys.reserve(entries.size());
  for (const auto& entry : entries)
    if (!keys.insert(entry.first).second) return false;
  return true;
}

}  // namespace hosq::toml::fast_doc_detail
