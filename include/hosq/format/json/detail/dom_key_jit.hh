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

namespace hosq::json::detail {

// Recognize frequent, complete quoted keys followed by a colon. The record
// decoder uses the returned wire width and key ID to build nodes and detect
// duplicates. Values and unrecognized keys stay in the reader.
class DomKeyJit {
 public:
  struct Field {
    std::array<char, 16> wire{};
    unsigned size{};
    unsigned observations{};
  };

  DomKeyJit() = default;
  DomKeyJit(const DomKeyJit&) = delete;
  auto operator=(const DomKeyJit&) -> DomKeyJit& = delete;

  DomKeyJit(DomKeyJit&&) = delete;
  auto operator=(DomKeyJit&&) -> DomKeyJit& = delete;

  ~DomKeyJit() {
    if (page_ != nullptr) munmap(page_, page_bytes);
  }

  // Estimate whether emitting native code pays off over many compact records.
  // Member order can vary. This bounded byte sample is only a cost hint:
  // strings may contain the same bytes; the parser validates every match.
  static auto worthwhile(const char* input, std::size_t bytes) noexcept -> bool {
    constexpr std::size_t sample = 4096;
    constexpr unsigned min_records = 1024;
    if (bytes < 65536) return false;
    const char* const end = input + sample;
    unsigned records{};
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
      ++records;
    }
    return records >= 4 && records * static_cast<std::uint64_t>(bytes) >=
                               static_cast<std::uint64_t>(min_records) * sample;
  }

  // Runtime-generated functions have no Clang function-type metadata.
#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  [[nodiscard]] auto match(const char* key) const noexcept -> unsigned {
    return kernel_(key);
  }

  [[gnu::noinline]] void observe(const char* key, unsigned size) noexcept {
    if (size < 4 || size > 15) return;
    auto end = fields_.begin() + count_;
    auto it =
        std::find_if(fields_.begin(), end, [&](const Field& field) -> bool {
          return field.size == size &&
                 std::memcmp(key, field.wire.data(), size) == 0;
        });
    if (it == end) {
      if (count_ == fields_.size()) return;
      ++count_;
      it->size = size;
      std::memcpy(it->wire.data(), key, size);
    }
    ++it->observations;
  }

  static constexpr unsigned training_rows = 16;

  [[nodiscard]] auto ready() const noexcept -> bool { return page_ != nullptr; }

  [[gnu::noinline]] void publish() noexcept {
    static_assert(Emitter::max_entry_bytes +
                      max_active * Emitter::max_field_bytes <=
                  page_bytes);
    // Populate the code in a writable mapping and then make it executable.
    // Never request a writable and executable page.
    void* next = mmap(nullptr, page_bytes, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANON, -1, 0);
    if (next == MAP_FAILED) return;

    Emitter emitter{.words = static_cast<Emitter::Word*>(next)};
    unsigned active{};
    // One entry keeps the caller's indirect branch target stable across keys.
    emitter.entry();
    for (unsigned i = 0; i < count_ && active < max_active; ++i) {
      const auto& f = fields_[i];
      if (f.observations < threshold) continue;
      ++active;
      emitter.field(f, i);
    }
    emitter.miss();

    if (active == 0 || mprotect(next, page_bytes, PROT_READ | PROT_EXEC) != 0) {
      munmap(next, page_bytes);
      return;
    }
    __builtin___clear_cache(
        static_cast<char*>(next),
        static_cast<char*>(next) + emitter.used * sizeof(Emitter::Word));
    page_ = next;
    // POSIX native code entry, using the platform's instruction ABI.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    kernel_ = reinterpret_cast<kernel_type>(next);
  }

 private:
  using kernel_type = unsigned (*)(const char*);
  static constexpr unsigned threshold = 4;
  static constexpr unsigned max_active = 16;
  static constexpr std::size_t page_bytes = 4096;

  // Emit overlapping four-byte comparisons, including the final quote and
  // colon. Key bytes occur only in immediates. Branch offsets depend
  // exclusively on the number of instructions emitted.
  struct Emitter {
#if defined(__x86_64__)
    using Word = std::uint8_t;
    static constexpr unsigned max_entry_bytes = 4 + 2 + 3;
    static constexpr unsigned max_field_bytes = 4 * 9 + 6;
#else
    using Word = std::uint32_t;
    static constexpr unsigned max_entry_bytes = 4 * sizeof(Word);
    static constexpr unsigned max_field_bytes = (4 * 5 + 2) * sizeof(Word);
#endif
    Word* words{};
    unsigned used = 0;

    void put(Word word) noexcept { words[used++] = word; }

#if defined(__x86_64__)
    void immediate(std::uint32_t value) noexcept {
      std::memcpy(words + used, &value, sizeof(value));
      used += sizeof(value);
    }

    void entry() noexcept {
      for (Word byte : std::array<Word, 6>{0xf3, 0x0f, 0x1e, 0xfa, 0x8b, 0x07})
        put(byte);  // endbr64; mov eax,[rdi] (SysV first argument)
    }

    void miss() noexcept {
      put(0x31);  // xor eax,eax
      put(0xc0);
      put(0xc3);  // ret
    }

    void field(const Field& spec, unsigned slot) noexcept {
      std::array<unsigned, 4> branches{};
      unsigned count = 0;
      for (unsigned offset = 0;; offset += 4) {
        offset = std::min(offset, spec.size - 4);
        std::uint32_t value{};
        std::memcpy(&value, spec.wire.data() + offset, sizeof(value));
        if (offset == 0) {
          put(0x3d);  // cmp eax,imm32
        } else {
          put(0x81);  // cmp dword ptr [rdi+offset],imm32
          put(0x7f);
          put(static_cast<Word>(offset));
        }
        immediate(value);
        put(0x75);  // jne next field
        branches[count++] = used;
        put(0);
        if (offset + 4 == spec.size) break;
      }
      put(0xb8);  // mov eax,packed
      immediate(spec.size | (slot << 4));
      put(0xc3);  // ret
      static_assert(max_field_bytes < 128);
      for (unsigned i = 0; i < count; ++i) {
        const auto at = branches[i];
        words[at] = static_cast<Word>(used - at - 1);
      }
    }
#else
    void entry() noexcept {
      put(0xd503245fu);  // bti c (hint on earlier ARM64 CPUs)
      put(0xb9400003u);  // ldr w3,[x0] (shared prefix)
    }

    void miss() noexcept {
      put(0x52800000u);  // mov w0,#0 (miss)
      put(0xd65f03c0u);  // ret
    }

    void field(const Field& spec, unsigned slot) noexcept {
      std::array<unsigned, 4> branches{};
      unsigned count = 0;
      for (unsigned offset = 0;; offset += 4) {
        offset = std::min(offset, spec.size - 4);
        std::uint32_t value{};
        std::memcpy(&value, spec.wire.data() + offset, sizeof(value));
        if (offset != 0)
          put(0xb8400001u | (offset << 12));           // ldur w1,[x0,#offset]
        put(0x52800002u | ((value & 0xffffu) << 5));   // movz w2,lo
        put(0x72a00002u | ((value >> 16) << 5));       // movk w2,hi,lsl #16
        put(offset == 0 ? 0x6b02007fu : 0x6b02003fu);  // cmp w3/w1,w2
        branches[count++] = used;
        put(0);
        if (offset + 4 == spec.size) break;
      }
      put(0x52800000u | ((spec.size | (slot << 4)) << 5));  // mov w0,#packed
      put(0xd65f03c0u);                                     // ret
      for (unsigned i = 0; i < count; ++i) {
        const auto at = branches[i];
        words[at] = 0x54000001u | ((used - at) << 5);  // b.ne next field
      }
    }
#endif
  };

  std::array<Field, 32> fields_{};
  kernel_type kernel_{};
  void* page_ = nullptr;
  unsigned count_{};
};

}  // namespace hosq::json::detail
#endif
