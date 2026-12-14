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
#if defined(__APPLE__) && defined(__aarch64__)
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>

namespace hosq::json::detail {

// One allowance per DOM parse, shared by all record and array kernels.
// Hits still cost emission and image comparison. Charge failed mapping
// attempts as well, including when the OS disallows executable mappings.
struct DomJitBudget {
  unsigned attempts = 64;
  unsigned mappings = 8;
};

// One idle mapping per kernel type and thread. An active reader owns its
// page exclusively, so a nested parse cannot retire the code it is using.
template <class Tag, bool UseApplePage = false>
class DomCodePage {
 public:
  static constexpr std::size_t capacity = 4096;
  DomCodePage() = default;
  DomCodePage(const DomCodePage&) = delete;
  auto operator=(const DomCodePage&) -> DomCodePage& = delete;

  ~DomCodePage() {
    if (active_.ptr) exchange();
  }

  // The second image may occupy the other 4 KiB of this mapping
  // only when explicitly reserved during creation of the first.
  auto has_second() const noexcept -> bool {
    if constexpr (UseApplePage)
      return active_.jit && active_.length >= 2 * capacity;
    return false;
  }

  auto second(DomJitBudget& budget, const void* image, std::size_t n) -> void* {
#if defined(__APPLE__) && defined(__aarch64__)
    if (!active_.jit || active_.length < 2 * capacity || !budget.attempts ||
        !n || n > capacity)
      return nullptr;
    --budget.attempts;
    auto* dst = static_cast<char*>(active_.ptr) + capacity;
    if (active_.second_size == n && std::memcmp(dst, image, n) == 0) return dst;
    pthread_jit_write_protect_np(0);
    std::memcpy(dst, image, n);
    sys_icache_invalidate(dst, n);
    pthread_jit_write_protect_np(1);
    active_.second_size = n;
    return dst;
#else
    (void)budget;
    (void)image;
    (void)n;
    return nullptr;
#endif
  }

  auto get() const noexcept -> void* { return active_.ptr; }

  [[gnu::noinline]] auto publish(DomJitBudget& budget, const void* image,
                                 std::size_t size) noexcept -> bool {
    if (!size || size > capacity || active_.ptr) return false;
    if (!budget.attempts) return false;
    --budget.attempts;
    auto& slot = idle();
    // Compare the complete position-independent instruction image.
    // No document pointers or partial hashes are used as cache keys.
    if (slot.size == size && std::memcmp(slot.ptr, image, size) == 0) {
      exchange();
      return true;
    }
#if defined(__APPLE__) && defined(__aarch64__)
    if constexpr (UseApplePage) {
      if (pthread_jit_write_protect_supported_np()) {
        if (!slot.jit && budget.mappings) {
          --budget.mappings;
          const std::size_t bytes =
              getpagesize() >= 8192 ? 2 * capacity : capacity;
          void* mem = mmap(nullptr, bytes, PROT_READ | PROT_WRITE | PROT_EXEC,
                           MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
          if (mem != MAP_FAILED) {
            if (slot.ptr) munmap(slot.ptr, slot.length);
            slot.ptr = mem;
            slot.length = bytes;
            slot.second_size = 0;
            slot.jit = true;
          }
        }
        if (slot.jit) {
          pthread_jit_write_protect_np(0);
          std::memcpy(slot.ptr, image, size);
          sys_icache_invalidate(slot.ptr, size);
          pthread_jit_write_protect_np(1);
          slot.size = size;
          exchange();
          return true;
        }
      }
    }
#endif
    if (!budget.mappings) return false;
    --budget.mappings;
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
  struct Plain {
    static constexpr std::size_t length = capacity;
  };

  struct Apple {
    bool jit{};
    std::size_t length = capacity;
    std::size_t second_size{};
  };

  struct Mapping : std::conditional_t<UseApplePage, Apple, Plain> {
    void* ptr{};
    std::size_t size{};

    ~Mapping() {
      if (ptr) munmap(ptr, this->length);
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
    if constexpr (UseApplePage) {
      std::swap(active_.jit, slot.jit);
      std::swap(active_.length, slot.length);
      std::swap(active_.second_size, slot.second_size);
    }
  }
};

}  // namespace hosq::json::detail
#endif
