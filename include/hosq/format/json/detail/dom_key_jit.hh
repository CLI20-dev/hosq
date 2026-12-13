#pragma once

#include "hosq/format/json/detail/dom_code_page.hh"

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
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
      if (++records >= 4 && records * static_cast<std::uint64_t>(bytes) >=
                                static_cast<std::uint64_t>(min_records) * sample)
        return true;
    }
    return false;
  }

  // Runtime-generated functions have no Clang function-type metadata.
#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  [[nodiscard]] auto match(const char* key) const noexcept -> unsigned {
    if (!direct_) return kernel_(key, fields_.data());
    const auto& entry = table_[index(key, first_, second_)];
    // The reader guarantees 17 readable bytes even for an unknown spelling.
    std::array<std::uint64_t, 2> input;
    std::memcpy(input.data(), key, sizeof(input));
    const auto diff = ((input[0] & entry.mask[0]) ^ entry.value[0]) |
                      ((input[1] & entry.mask[1]) ^ entry.value[1]);
    return diff == 0 ? entry.packed : 0;
  }

  [[gnu::noinline]] void observe(const char* key, unsigned size,
                                 unsigned pos = 8) noexcept {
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
    if (pos < 8 && size <= 8) {
      auto& p = prediction_[pos];
      const auto id = static_cast<unsigned>(it - fields_.begin());
      if (!p.hits) {
        std::memcpy(&p.value, key, size);
        p.mask = ~std::uint64_t{} >> (64 - 8 * size);
        p.packed = size | (id << 4);
      }
      if ((p.packed >> 4) == id) ++p.hits;
    }
  }

  // A position is a hint, never proof of identity. The caller has at
  // least 17 readable bytes. Both paths return the same duplicate-check ID.
  auto predict(const char* key, unsigned pos) const noexcept -> unsigned {
    const auto& p = prediction_[pos];
    if (p.hits == training_rows) {
      std::uint64_t word;
      std::memcpy(&word, key, sizeof(word));
      if ((word & p.mask) == p.value) return p.packed;
    }
    return match(key);
  }

  auto predictable() const noexcept -> bool {
    return std::any_of(prediction_.begin(), prediction_.end(),
                       [](const auto& p) { return p.hits == training_rows; });
  }

  static constexpr unsigned training_rows = 16;

  [[nodiscard]] auto ready() const noexcept -> bool {
    return direct_ || kernel_ != nullptr;
  }

  [[gnu::noinline]] void publish(DomJitBudget& budget) noexcept {
    if (!budget.attempts || ready()) return;
    static_assert(Emitter::max_entry_bytes +
                      max_active * Emitter::max_field_bytes <=
                  page_bytes);
    std::array<unsigned, max_active> ids;
    unsigned active{};
    bool common = true;
    unsigned emitted{};
    unsigned shortest = 16;
    for (unsigned i = 0; i < count_ && active < max_active; ++i) {
      const auto& f = fields_[i];
      if (f.observations < threshold) continue;
      if (active && std::memcmp(fields_[ids[0]].wire.data(), f.wire.data(), 4))
        common = false;
      ids[active++] = i;
      emitted |= 1U << i;
      shortest = std::min(shortest, f.size);
    }
    // A prediction may only return an ID recognized by the fallback matcher.
    for (auto& p : prediction_) {
      if (!(emitted & (1U << (p.packed >> 4)))) p.hits = 0;
    }

    if (!active) return;
    // Short chains with distinct prefixes reject most candidates cheaply.
    if (active >= (common ? 6u : 10u) &&
        build_table(ids.data(), active, shortest, common)) {
      direct_ = true;
      return;
    }
    std::array<Emitter::Word, page_bytes / sizeof(Emitter::Word)> image;
    Emitter emitter{.words = image.data()};
    emitter.entry();
    const bool shared = common && active > 1;
    if (shared) emitter.prefix(ids[0]);
    for (unsigned j = 0; j < active; ++j) {
      const auto i = ids[j];
      emitter.field(fields_[i], i, shared);
    }
    emitter.miss();
    if (!page_.publish(budget, image.data(),
                       emitter.used * sizeof(Emitter::Word)))
      return;
    // POSIX native code entry, using the platform's instruction ABI.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    kernel_ = reinterpret_cast<kernel_type>(page_.get());
  }

 private:
  using kernel_type = unsigned (*)(const char*, const Field*);
  static constexpr unsigned threshold = 4;
  static constexpr unsigned max_active = 16;
  static constexpr std::size_t page_bytes = DomCodePage<DomKeyJit>::capacity;

  struct Entry {
    std::array<std::uint64_t, 2> value, mask;
    unsigned packed;
  };

  static auto index(const char* key, unsigned a, unsigned b) noexcept
      -> unsigned {
    return (static_cast<unsigned char>(key[a]) +
            7u * static_cast<unsigned char>(key[b])) &
           63u;
  }

  // Only inspect positions present in every active spelling. Using the same
  // offset twice would discard low bits, so pair a single discriminator with
  // the last shared byte. Unknown keys still require an exact match.
  auto build_table(const unsigned* ids, unsigned active, unsigned shortest,
                   bool common) noexcept -> bool {
    const unsigned start = common ? 4 : 1;
    for (unsigned a = start; a < shortest - 1; ++a) {
      for (unsigned b = start - 1; b < shortest - 1; ++b) {
        if (a == b) continue;
        std::uint64_t used{};
        bool collision = false;
        for (unsigned j = 0; j < active; ++j) {
          const auto i = ids[j];
          const auto bit = std::uint64_t{1}
                           << index(fields_[i].wire.data(), a, b);
          if (used & bit) {
            collision = true;
            break;
          }
          used |= bit;
        }
        if (collision) continue;
        table_.fill({});
        first_ = a;
        second_ = b;
        for (unsigned j = 0; j < active; ++j) {
          const auto i = ids[j];
          const auto& f = fields_[i];
          auto& entry = table_[index(f.wire.data(), a, b)];
          std::memcpy(entry.value.data(), f.wire.data(), f.size);
          std::memset(entry.mask.data(), 0xff, f.size);
          entry.packed = f.size | (i << 4);
        }
        return true;
      }
    }
    return false;
  }

  // Emit overlapping four-byte comparisons, including the final quote and
  // colon. The second argument points at this matcher's observed fields.
  // Only field indices, lengths and offsets enter the instruction image.
  struct Emitter {
#if defined(__x86_64__)
    using Word = std::uint8_t;
    static constexpr unsigned max_entry_bytes = 4 + 2 + 6 + 2 + 3 + 3;
    static constexpr unsigned max_field_bytes = 4 * (3 + 6 + 2) + 6;
#else
    using Word = std::uint32_t;
    static constexpr unsigned max_entry_bytes = 10 * sizeof(Word);
    static constexpr unsigned max_field_bytes = (4 * 5 + 2) * sizeof(Word);
#endif
    static constexpr auto displacement(unsigned slot) noexcept -> unsigned {
      return static_cast<unsigned>(slot * sizeof(Field) + offsetof(Field, wire));
    }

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

    void prefix(unsigned slot) noexcept {
      put(0x3b);  // cmp eax,[rsi+disp32]
      put(0x86);
      immediate(displacement(slot));
      put(0x74);  // je past the miss return
      put(3);
      miss();
    }

    void field(const Field& spec, unsigned slot, bool shared) noexcept {
      std::array<unsigned, 4> branches{};
      unsigned count = 0;
      for (unsigned offset = shared ? 4 : 0;; offset += 4) {
        offset = std::min(offset, spec.size - 4);
        if (offset) {
          put(0x8b);  // mov ecx,[rdi+offset]
          put(0x4f);
          put(static_cast<Word>(offset));
        }
        put(0x3b);  // cmp eax/ecx,[rsi+disp32]
        put(offset ? 0x8e : 0x86);
        immediate(displacement(slot) + offset);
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

    void prefix(unsigned slot) noexcept {
      static_assert(sizeof(Field) % 4 == 0 && offsetof(Field, wire) == 0);
      put(0xb9400022u | ((displacement(slot) / 4) << 10));  // ldr w2,[x1,#disp]
      put(0x6b02007fu);                             // cmp w3,w2
      put(0x54000060u);                             // b.eq past the miss return
      miss();
    }

    void field(const Field& spec, unsigned slot, bool shared) noexcept {
      std::array<unsigned, 4> branches{};
      unsigned count = 0;
      for (unsigned offset = shared ? 4 : 0;; offset += 4) {
        offset = std::min(offset, spec.size - 4);
        if (offset) put(0xb8400004u | (offset << 12));  // ldur w4,[x0,#offset]
        const auto disp = displacement(slot) + offset;
        if (disp % 4 == 0) {
          put(0xb9400022u | ((disp / 4) << 10));  // ldr w2,[x1,#disp]
        } else {
          put(0x91000022u | (disp << 10));  // add x2,x1,#disp
          put(0xb9400042u);                 // ldr w2,[x2]
        }
        put(offset == 0 ? 0x6b02007fu : 0x6b02009fu);  // cmp w3/w4,w2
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

  struct Prediction {
    std::uint64_t value{}, mask{};
    unsigned packed{}, hits{};
  };

  std::array<Prediction, 8> prediction_{};
  std::array<Field, 32> fields_{};
  // Only read after build_table initializes every slot and enables direct_.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
  std::array<Entry, 64> table_;
  unsigned first_{}, second_{};
  bool direct_{};
  kernel_type kernel_{};
  DomCodePage<DomKeyJit> page_;
  unsigned count_{};
};

}  // namespace hosq::json::detail
#endif
