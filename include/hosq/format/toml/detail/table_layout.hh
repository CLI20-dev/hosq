#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/reader_base.hh"

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::toml::layout {

// A table header changes the scope of every following assignment. Record the
// order and spans of already encoded keys and scalars, then emit assignments
// before subtables. No user pipeline runs twice.
class Tables {
  struct Entry {
    TokenType type;
    std::size_t key;
    std::size_t value;
    std::size_t end;
    std::size_t next;
  };

  std::vector<Entry> entries_;
  std::vector<std::size_t> open_;
  std::size_t cursor_ = 0;

  [[nodiscard]] auto is_table_array(std::size_t i) const -> bool {
    const auto& e = entries_[i];
    if (e.type != TokenType::ArrayBegin || i + 1 == e.next) return false;
    for (++i; i < e.next; i = entries_[i].next)
      if (entries_[i].type != TokenType::ObjectBegin) return false;
    return true;
  }

 public:
  void begin(TokenType type, std::size_t offset) {
    if (entries_.empty()) cursor_ = offset;
    open_.push_back(entries_.size());
    entries_.push_back({.type = type, .key = cursor_, .value = offset, .end = 0, .next = 0});
    cursor_ = offset;
  }

  void end(std::size_t offset) {
    auto& e = entries_[open_.back()];
    open_.pop_back();
    e.end = offset;
    e.next = entries_.size();
    cursor_ = offset;
  }

  template <class Append>
  auto render(std::string& output, Append append) const -> bool {
    const auto start = entries_.front().key;
    const std::string storage(output, start);
    output.resize(start);
    const std::string_view text(storage);
    auto key = [&](const Entry& e) -> std::string_view {
      return text.substr(e.key - start, e.value - e.key);
    };
    auto inline_value = [&](auto&& self, std::size_t i) -> bool {
      const auto& e = entries_[i];
      if (e.type == TokenType::Scalar) return append(text.substr(e.value - start, e.end - e.value));
      const bool array = e.type == TokenType::ArrayBegin;
      if (!append(array ? "[" : "{")) return false;
      for (auto j = i + 1; j < e.next; j = entries_[j].next) {
        if (j != i + 1 && !append(", ")) return false;
        if (!array && (!append(key(entries_[j])) || !append(" = "))) return false;
        if (!self(self, j)) return false;
      }
      return append(array ? "]" : "}");
    };

    std::string path;
    auto table = [&](auto&& self, std::size_t i, bool array) -> bool {
      if (i != 0) {
        if (output.size() != start && !append("\n")) return false;
        if (!append(array ? "[[" : "[") || !append(path) || !append(array ? "]]\n" : "]\n"))
          return false;
      }
      const auto stop = entries_[i].next;
      for (auto j = i + 1; j < stop; j = entries_[j].next) {
        const auto& e = entries_[j];
        if (e.type == TokenType::ObjectBegin || is_table_array(j)) continue;
        if (!append(key(e)) || !append(" = ") || !inline_value(inline_value, j) || !append("\n"))
          return false;
      }
      for (auto j = i + 1; j < stop; j = entries_[j].next) {
        const auto& e = entries_[j];
        if (e.type != TokenType::ObjectBegin && !is_table_array(j)) continue;
        const auto prefix = path.size();
        if (prefix) path += '.';
        path += key(e);
        if (e.type == TokenType::ObjectBegin) {
          if (!self(self, j, false)) return false;
        } else {
          for (auto k = j + 1; k < e.next; k = entries_[k].next)
            if (!self(self, k, true)) return false;
        }
        path.resize(prefix);
      }
      return true;
    };
    return table(table, 0, false);
  }
};

struct Inline {};

}  // namespace hosq::toml::layout
