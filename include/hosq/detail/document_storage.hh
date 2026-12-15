#pragma once

#include <concepts>
#include <cstddef>
#include <cstring>
#include <functional>
#include <memory>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace hosq {

class Dom;

}

namespace hosq::detail {

// Stable allocations outlive the decoded value. Large arrays keep their
// original allocation; arena cleanup also runs non-trivial element destructors.
class DocumentStorage {
  struct Cleanup {
    Cleanup* previous;
    void (*destroy)(Cleanup*);
  };

  template <class T>
  struct Buffer : Cleanup {
    T values;
  };

  std::pmr::monotonic_buffer_resource arena_;
  Cleanup* last_{};
  std::string_view wire_;

  template <class T>
  auto retain(T&& values) -> const T& {
    using Node = Buffer<T>;
    auto* node = std::construct_at(
        static_cast<Node*>(arena_.allocate(sizeof(Node), alignof(Node))),
        Node{
            {last_,
             [](Cleanup* n) -> auto { std::destroy_at(static_cast<Node*>(n)); }},
            std::forward<T>(values)});
    last_ = node;
    return node->values;
  }

  // Set only for a top-level Document<Dom>. Nested DOM fields and
  // user pipelines always produce independently owned values.
  Dom* destination_{};
  std::span<char> input_;

 public:
  DocumentStorage(Dom& destination, std::span<char> input)
      : destination_(&destination), input_(input) {}

  [[nodiscard]] auto destination() const noexcept -> Dom* {
    return destination_;
  }

  [[nodiscard]] auto input() const noexcept -> std::span<char> { return input_; }

  DocumentStorage() = default;

  explicit DocumentStorage(std::span<std::byte> scratch)
      : arena_(scratch.data(), scratch.size()) {}

  DocumentStorage(const DocumentStorage&) = delete;
  DocumentStorage(DocumentStorage&&) = delete;
  auto operator=(const DocumentStorage&) -> DocumentStorage& = delete;
  auto operator=(DocumentStorage&&) -> DocumentStorage& = delete;

  void bind(std::string_view wire) { wire_ = wire; }

  ~DocumentStorage() { reset(); }

  void reset() noexcept {
    while (last_) {
      auto* node = last_;
      last_ = node->previous;
      node->destroy(node);
    }
    wire_ = {};
    arena_.release();
  }

  auto bytes(std::size_t n) -> char* {
    return static_cast<char*>(arena_.allocate(n, alignof(char)));
  }

  auto save(std::string_view text) -> std::string_view {
    if (text.empty()) return {};
    // A binary reader may return a slice, or scratch owned by its cursor.
    if (!wire_.empty() && !std::less<>{}(text.data(), wire_.data()) &&
        !std::less<>{}(wire_.data() + wire_.size(), text.data() + text.size()))
      return text;
    auto* p = bytes(text.size());
    std::memcpy(p, text.data(), text.size());
    return {p, text.size()};
  }

  auto keep(std::string&& text) -> std::string_view {
    if (text.size() <= std::string{}.capacity()) return save(text);
    return retain(std::move(text));
  }

  template <class T>
    requires std::is_trivially_destructible_v<T>
  auto slots(std::size_t n) -> T* {
    return std::pmr::polymorphic_allocator<T>(&arena_).allocate(n);
  }

  template <class T>
    requires std::is_arithmetic_v<T>
  auto copy(std::span<const T> values) -> std::span<const T> {
    if (values.empty()) return {};
    auto* p = static_cast<T*>(arena_.allocate(values.size_bytes(), alignof(T)));
    std::memcpy(p, values.data(), values.size_bytes());
    return std::span(p, values.size());
  }

  template <class T>
  auto keep(std::vector<T> values) -> std::span<const T> {
    if (values.empty()) return {};
    if constexpr (std::same_as<T, bool>) {
      auto* p = static_cast<bool*>(
          arena_.allocate(values.size() * sizeof(bool), alignof(bool)));
      std::uninitialized_copy(values.begin(), values.end(), p);
      return std::span(p, values.size());
    } else {
      return retain(std::move(values));
    }
  }
};

template <class State>
auto document_storage(const State& state) noexcept -> DocumentStorage* {
  if constexpr (requires { state.document_storage; })
    return state.document_storage;
  else
    return nullptr;
}

}  // namespace hosq::detail
