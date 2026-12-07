#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <type_traits>
#include <vector>

#include "hosq/frame_storage.hh"

namespace hosq::detail {

template <class Frame, std::size_t Capacity>
class FixedFrameStack {
  // Pop and clear only move the logical end; frames cannot own resources.
  static_assert(std::is_trivially_destructible_v<Frame>);

 public:
  FixedFrameStack() = default;

  ~FixedFrameStack() = default;

  FixedFrameStack(FixedFrameStack&& other) noexcept(
      std::is_nothrow_copy_assignable_v<Frame>)
      : FixedFrameStack(static_cast<const FixedFrameStack&>(other)) {}

  auto operator=(FixedFrameStack&& other) noexcept(
      std::is_nothrow_copy_assignable_v<Frame>) -> FixedFrameStack& {
    return *this = static_cast<const FixedFrameStack&>(other);
  }

  FixedFrameStack(const FixedFrameStack& other) { *this = other; }

  auto operator=(const FixedFrameStack& other) -> FixedFrameStack& {
    if (this != &other) {
      size_ = other.size_;
      // Checkpoints copy the live prefix, not the maximum nesting depth.
      std::copy_n(other.frames_.begin(), size_, frames_.begin());
    }
    return *this;
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t { return size_; }

  [[nodiscard]] auto empty() const noexcept -> bool { return size_ == 0; }

  [[nodiscard]] auto back() noexcept -> Frame& {
    assert(!empty());
    return frames_[size_ - 1];
  }

  [[nodiscard]] auto back() const noexcept -> const Frame& {
    assert(!empty());
    return frames_[size_ - 1];
  }

  void push_back(Frame frame) noexcept {
    assert(size_ < Capacity);
    frames_[size_++] = frame;
  }

  void emplace_back(Frame frame) noexcept { push_back(frame); }

  void clear() noexcept { size_ = 0; }

  void pop_back() noexcept {
    assert(!empty());
    --size_;
  }

 private:
  std::array<Frame, Capacity> frames_{};
  std::size_t size_ = 0;
};

template <class Frame, std::size_t Depth, FrameStorage Storage>
using FrameStack =
    std::conditional_t<Storage == FrameStorage::fixed,
                       FixedFrameStack<Frame, Depth>, std::vector<Frame>>;

}  // namespace hosq::detail
