#pragma once

#if defined(__clang__)
#if __has_feature(cfi_icall)
// Indirect-call CFI only admits compiler-registered function entries.
#define HOSQ_JSON_DOM_CFI_ICALL 1
#endif
#endif

#if defined(HOSQ_ENABLE_JSON_DOM_JIT) && HOSQ_ENABLE_JSON_DOM_JIT &&          \
    defined(__aarch64__) && defined(__AARCH64EL__) && !defined(__arm64e__) && \
    !defined(HOSQ_JSON_DOM_CFI_ICALL) &&                                      \
    (defined(__APPLE__) || defined(__linux__)) &&                             \
    !defined(HOSQ_TEST_ONLY_SLOW_PATH)
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage, *-macro-to-enum)
#define HOSQ_JSON_DOM_NATIVE_KEYS 1

#include <sys/mman.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hosq::json::detail {

// One learner belongs to one document. Each kernel recognizes complete
// quoted keys including the colon, and returns a 1-based observation index.
// Numeric conversion, UTF-8 validation and DOM storage stay in the reader.
class DomKeyJit {
 public:
  struct Field {
    std::array<char, 16> wire{};
    unsigned size{};
    unsigned hash{};
    unsigned kinds{};
    std::array<unsigned char, 4> observations{};
  };

  DomKeyJit() = default;
  DomKeyJit(const DomKeyJit&) = delete;
  auto operator=(const DomKeyJit&) -> DomKeyJit& = delete;

  DomKeyJit(DomKeyJit&&) = delete;
  auto operator=(DomKeyJit&&) -> DomKeyJit& = delete;

  ~DomKeyJit() {
    if (page_ != nullptr) munmap(page_, page_bytes);
  }

  // Estimate whether emitting native code pays off over many records with a
  // recurring first member. This bounded byte sample is only a cost hint:
  // strings may contain the same bytes; the parser validates every match.
  static auto worthwhile(const char* input, std::size_t bytes) noexcept -> bool {
    constexpr std::size_t sample = 4096;
    constexpr unsigned min_records = 1024;
    if (bytes < 65536) return false;
    const char* const end = input + sample;
    const char* first_key = nullptr;
    std::size_t first_length{};
    unsigned records{}, repeats{};
    const char* p = input;
    while (end - p >= 16) {
      const void* found =
          std::memchr(p, '}', static_cast<std::size_t>(end - p - 15));
      if (found == nullptr) break;
      const char* close = static_cast<const char*>(found);
      p = close + 1;
      // A nested last value rules out a record of scalar members.
      if (close != input && (close[-1] == ']' || close[-1] == '}')) continue;
      if (std::memcmp(p, ",{\"", 3) != 0) continue;
      const char* key = p + 3;
      ++records;
      if (first_key == nullptr) {
        const void* quote = std::memchr(key, '"', 12);
        if (quote == nullptr) continue;
        first_key = key;
        first_length = static_cast<const char*>(quote) - key + 1;
      }
      if (std::memcmp(key, first_key, first_length) == 0) ++repeats;
    }
    return records >= 4 && repeats * 3 >= records * 2 &&
           records * static_cast<std::uint64_t>(bytes) >= min_records * sample;
  }

  static auto scalar_kind(char c) noexcept -> unsigned {
    if (c == '"') return 1;
    if (c == '-' || static_cast<unsigned>(c - '0') < 10) return 2;
    if (c == 't' || c == 'f') return 4;
    return c == 'n' ? 8 : 0;
  }

  // Runtime-generated functions have no Clang function-type metadata.
#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  [[nodiscard]] auto match(const char* key) const noexcept -> const Field* {
    const auto fn = buckets_[bucket(key)];
    if (fn == nullptr) return nullptr;
    const unsigned slot = fn(key);
    return slot == 0 ? nullptr : &fields_[slot - 1];
  }

  [[gnu::noinline]] void observe(const char* key, unsigned size, unsigned hash,
                                 unsigned kind) noexcept {
    if (disabled_ || kind == 0 || size < 4 || size > 15) return;
    auto end = fields_.begin() + count_;
    auto it =
        std::find_if(fields_.begin(), end, [&](const Field& field) -> bool {
          return field.size == size &&
                 std::memcmp(key, field.wire.data(), size) == 0;
        });
    if (it == end) {
      if (count_ == fields_.size() || active_ == max_active) return;
      ++count_;
      it->size = size;
      it->hash = hash;
      std::memcpy(it->wire.data(), key, size);
    }
    if ((it->kinds & kind) != 0) return;
    auto& seen = it->observations[static_cast<unsigned>(std::countr_zero(kind))];
    if (seen >= threshold) return;
    ++seen;
    if (seen != threshold) return;
    if (it->kinds == 0) {
      if (active_ == max_active) return;
      ++active_;
      dirty_ = true;
    }
    it->kinds |= kind;
  }

  [[nodiscard]] auto ready() const noexcept -> bool { return page_ != nullptr; }

  void begin_object() noexcept {
    if (dirty_) publish();
  }

 private:
  using kernel_type = unsigned (*)(const char*);
  static constexpr unsigned threshold = 32;
  static constexpr unsigned max_active = 16;
  static constexpr unsigned bucket_count = 16;
  static constexpr std::size_t page_bytes = 4096;

  static auto bucket(const char* p) noexcept -> unsigned {
    return static_cast<unsigned char>(p[1]) % bucket_count;
  }

  // Emit overlapping four-byte comparisons, including the final quote and
  // colon. Key bytes occur only in MOV immediates. Branch offsets depend
  // exclusively on the number of instructions emitted.
  struct Emitter {
    std::uint32_t* words{};
    unsigned used = 0;

    void put(std::uint32_t word) noexcept { words[used++] = word; }

    void field(const Field& spec, unsigned slot) noexcept {
      std::array<unsigned, 4> branches{};
      unsigned count = 0;
      for (unsigned offset = 0;; offset += 4) {
        offset = std::min(offset, spec.size - 4);
        std::uint32_t value{};
        std::memcpy(&value, spec.wire.data() + offset, sizeof(value));
        put(0xb8400001u | (offset << 12));            // ldur w1,[x0,#offset]
        put(0x52800002u | ((value & 0xffffu) << 5));  // movz w2,lo
        put(0x72a00002u | ((value >> 16) << 5));      // movk w2,hi,lsl #16
        put(0x6b02003fu);                             // cmp w1,w2
        branches[count++] = used;
        put(0);
        if (offset + 4 == spec.size) break;
      }
      put(0x52800000u | ((slot + 1) << 5));  // mov w0,#slot+1
      put(0xd65f03c0u);                      // ret
      for (unsigned i = 0; i < count; ++i) {
        const auto at = branches[i];
        words[at] = 0x54000001u | ((used - at) << 5);  // b.ne next field
      }
    }
  };

  [[gnu::noinline]] void publish() noexcept {
    dirty_ = false;
    static_assert((max_active * (4 * 5 + 2) + bucket_count * 3) *
                      sizeof(std::uint32_t) <=
                  page_bytes);
    // Finish the replacement in a fresh writable mapping. Old kernels stay
    // executable until publication succeeds. Never request a writable and
    // executable page or change the hosting thread's JIT protection state.
    void* next = mmap(nullptr, page_bytes, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANON, -1, 0);
    if (next == MAP_FAILED) {
      disabled_ = true;
      return;
    }
    auto* words = static_cast<std::uint32_t*>(next);
    Emitter emitter{.words = words};
    std::array<kernel_type, bucket_count> entries{};
    for (unsigned b = 0; b < bucket_count; ++b) {
      for (unsigned i = 0; i < count_; ++i) {
        const auto& f = fields_[i];
        if (f.kinds == 0 || bucket(f.wire.data()) != b) continue;
        if (entries[b] == nullptr) {
          // POSIX native code entry, using the platform's instruction ABI.
          // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
          entries[b] = reinterpret_cast<kernel_type>(words + emitter.used);
          emitter.put(0xd503245fu);  // bti c (hint on earlier ARM64 CPUs)
        }
        emitter.field(f, i);
      }
      if (entries[b] != nullptr) {
        emitter.put(0x52800000u);  // mov w0,#0 (miss)
        emitter.put(0xd65f03c0u);  // ret
      }
    }
    if (mprotect(next, page_bytes, PROT_READ | PROT_EXEC) != 0) {
      munmap(next, page_bytes);
      disabled_ = true;
      return;
    }
    __builtin___clear_cache(
        static_cast<char*>(next),
        static_cast<char*>(next) + emitter.used * sizeof(*words));
    if (page_ != nullptr) munmap(page_, page_bytes);
    page_ = next;
    buckets_ = entries;
  }

  std::array<Field, 32> fields_{};
  std::array<kernel_type, bucket_count> buckets_{};
  void* page_ = nullptr;
  unsigned count_{};
  unsigned active_{};
  bool dirty_{};
  bool disabled_{};
};

}  // namespace hosq::json::detail
#endif
