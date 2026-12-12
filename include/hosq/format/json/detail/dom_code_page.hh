#pragma once

#if defined(__clang__)
#if __has_feature(cfi_icall)
// Indirect-call CFI only admits compiler-registered function entries.
#define HOSQ_JSON_DOM_CFI_ICALL 1
#endif
#endif

#if defined(HOSQ_ENABLE_JSON_DOM_JIT) && HOSQ_ENABLE_JSON_DOM_JIT && \
    ((defined(__aarch64__) && defined(__AARCH64EL__) &&              \
      !defined(__arm64e__)) ||                                       \
     (defined(__x86_64__) && !defined(__ILP32__))) &&                \
    !defined(HOSQ_JSON_DOM_CFI_ICALL) &&                             \
    (defined(__APPLE__) || defined(__linux__)) &&                    \
    !defined(HOSQ_TEST_ONLY_SLOW_PATH)
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage, *-macro-to-enum)
#define HOSQ_JSON_DOM_NATIVE_KEYS 1

#include <sys/mman.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

namespace hosq::json::detail {

// One idle mapping per kernel type and thread. An active reader owns its
// page exclusively, so a nested parse cannot retire the code it is using.
template <class Tag>
class DomCodePage {
 public:
  static constexpr std::size_t capacity = 4096;
  DomCodePage() = default;
  DomCodePage(const DomCodePage&) = delete;
  auto operator=(const DomCodePage&) -> DomCodePage& = delete;

  ~DomCodePage() {
    if (active_.ptr) exchange();
  }

  auto get() const noexcept -> void* { return active_.ptr; }

  [[gnu::noinline]] auto publish(const void* image, std::size_t size) noexcept
      -> bool {
    if (!size || size > capacity || active_.ptr) return false;
    auto& slot = idle();
    // Compare the complete position-independent image, including literals.
    // No document pointers or partial hashes are used as cache keys.
    if (slot.size == size && std::memcmp(slot.ptr, image, size) == 0) {
      exchange();
      return true;
    }
    void* page = mmap(nullptr, capacity, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANON, -1, 0);
    if (page == MAP_FAILED) return false;
    std::memcpy(page, image, size);
    if (mprotect(page, capacity, PROT_READ | PROT_EXEC) != 0) {
      munmap(page, capacity);
      return false;
    }
    auto* start = static_cast<char*>(page);
    __builtin___clear_cache(start, start + size);
    active_.ptr = page;
    active_.size = size;
    return true;
  }

 private:
  struct Mapping {
    void* ptr{};
    std::size_t size{};

    ~Mapping() {
      if (ptr) munmap(ptr, capacity);
    }
  } active_;

  static auto idle() noexcept -> Mapping& {
    static thread_local Mapping slot;
    return slot;
  }

  void exchange() noexcept {
    auto& slot = idle();
    std::swap(active_.ptr, slot.ptr);
    std::swap(active_.size, slot.size);
  }
};

}  // namespace hosq::json::detail
#endif
