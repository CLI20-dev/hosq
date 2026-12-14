#pragma once

#include "hosq/format/json/detail/dom_code_page.hh"

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS) && defined(__aarch64__)
namespace hosq::json::detail {

// Fixed-width printable ASCII strings inside compact record arrays.
// The caller provides uncommitted slots. A miss leaves the cursor unchanged.
class DomArrayReaderJit {
  DomCodePage<DomArrayReaderJit> page_;
  unsigned width_{};
  unsigned count_{};
  unsigned misses_{};

 public:
  [[gnu::noinline]] void prepare(DomJitBudget& budget, unsigned width,
                                 unsigned count) noexcept {
    if (!width || width > 15 || count < 8 || count > 4096) return;
    // x0 input, x1 destination nodes, x2 header, x3 length/offset,
    // w4 remaining elements. Reject quotes, escapes, controls and non-ASCII.
    const std::array<std::uint32_t, 42> image{
        0xd503245fu,                            // bti c
        0x4f01e450u,                            // movi v16.16b, #0x22
        0x4f02e791u,                            // movi v17.16b, #0x5c
        0x4f01e412u,                            // movi v18.16b, #0x20
        0x4f03e7d3u,                            // movi v19.16b, #0x7e
        0xd280002au,                            // mov x10, #0x1
        0xd3607d4au,                            // lsl x10, x10, #32
        0xd280000bu | ((width + 3) << 5),       // mov x11, width+3
        0xd3607d6bu,                            // lsl x11, x11, #32
        0x5280058cu,                            // mov w12, #0x2c
        0x39400005u,                            // ldrb w5, [x0]
        0x710088bfu,                            // cmp w5, #0x22
        0x54000381u,                            // b.ne 0xa0 <miss>
        0x39400006u | ((width + 1) << 10),      // ldrb w6, [x0, width+1]
        0x710088dfu,                            // cmp w6, #0x22
        0x54000321u,                            // b.ne 0xa0 <miss>
        0x3cc01004u,                            // ldur q4, [x0, #0x1]
        0x6e308c85u,                            // cmeq v5.16b, v4.16b, v16.16b
        0x6e318c86u,                            // cmeq v6.16b, v4.16b, v17.16b
        0x6e243647u,                            // cmhi v7.16b, v18.16b, v4.16b
        0x6e333484u,                            // cmhi v4.16b, v4.16b, v19.16b
        0x4ea61ca5u,                            // orr v5.16b, v5.16b, v6.16b
        0x4ea71c84u,                            // orr v4.16b, v4.16b, v7.16b
        0x4ea51c84u,                            // orr v4.16b, v4.16b, v5.16b
        0x0f0c8484u,                            // shrn v4.8b, v4.8h, #0x4
        0x9e660089u,                            // fmov x9, d4
        0xf240013fu | ((4 * width - 1) << 10),  // tst x9, low 4*width bits
        0x540001a1u,                            // b.ne 0xa0 <miss>
        0x71000484u,                            // subs w4, w4, #0x1
        0x52800ba5u,                            // mov w5, #0x5d
        0x1a8c00a5u,                            // csel w5, w5, w12, eq
        0x39400006u | ((width + 2) << 10),      // ldrb w6, [x0, width+2]
        0x6b0500dfu,                            // cmp w6, w5
        0x540000e1u,                            // b.ne 0xa0 <miss>
        0xa8810c22u,                            // stp x2, x3, [x1], #0x10
        0x8b0a0042u,                            // add x2, x2, x10
        0x8b0b0063u,                            // add x3, x3, x11
        0x91000000u | ((width + 3) << 10),      // add x0, x0, width+3
        0x35fffc84u,                            // cbnz w4, 0x28 <loop>
        0xd65f03c0u,                            // ret
        0xd2800000u,                            // mov x0, #0x0
        0xd65f03c0u,                            // ret
    };
    if (page_.publish(budget, image.data(), sizeof(image))) {
      count_ = count;
      width_ = width;
    }
  }

#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  auto read(char*& wire, const char* end, const char* base, void* dst,
            unsigned first, unsigned available, unsigned attr) noexcept
      -> unsigned {
    if (!count_ || available < count_ ||
        end - wire < static_cast<std::ptrdiff_t>(count_ * (width_ + 3) + 17) ||
        *wire != '[')
      return 0;
    const std::uint64_t header = attr | (std::uint64_t{first + 1} << 32);
    const std::uint64_t payload =
        width_ | (static_cast<std::uint64_t>(wire + 2 - base) << 32);
    using Kernel =
        char* (*)(char*, void*, std::uint64_t, std::uint64_t, unsigned);
    auto* next = reinterpret_cast<Kernel>(page_.get())(wire + 1, dst, header,
                                                       payload, count_);
    if (!next) {
      if (++misses_ == 8) count_ = 0;
      return 0;
    }
    misses_ = 0;
    wire = next;
    return count_;
  }
};

// Emit a string-array prefix, leaving the final sibling to the ordinary
// writer. Each node must have the expected link, width and immutable hint.
class DomArrayWriterJit {
  // Keep the first width's page for the entire write, including across
  // arrays of other widths. A failed publication is never retried.
  DomCodePage<DomArrayWriterJit> page_;
  unsigned width_{};

 public:
#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  [[gnu::noinline]] auto write(char* out, const void* nodes, const char* arena,
                               std::size_t size, std::uint64_t header,
                               unsigned width, unsigned count) noexcept
      -> char* {
    if (!width || width > 8 || size < 8 || !count) return nullptr;
    if (!width_) {
      width_ = width;
      prepare(width);
    }
    if (width_ != width || !page_.get()) return nullptr;
    using Kernel = char* (*)(char*, const void*, const char*, std::size_t,
                             std::uint64_t, unsigned);
    return reinterpret_cast<Kernel>(page_.get())(out, nodes, arena, size - 8,
                                                 header, count);
  }

 private:
  void prepare(unsigned width) noexcept {
    // x0 output, x1 nodes, x2 immutable bytes, x3 last safe offset,
    // x4 expected header, w5 remaining elements.
    const std::array<std::uint32_t, 25> image{
        0xd503245fu,                        // bti c
        0x52800449u,                        // mov w9, #0x22
        0x5280058au,                        // mov w10, #0x2c
        0xd280002bu,                        // mov x11, #0x1
        0xd3607d6bu,                        // lsl x11, x11, #32
        0xa8c11c26u,                        // ldp x6, x7, [x1], #0x10
        0xeb0400dfu,                        // cmp x6, x4
        0x54000201u,                        // b.ne 0x5c <miss>
        0x710000ffu | (width << 10),        // cmp w7, width
        0x540001c1u,                        // b.ne 0x5c <miss>
        0xd360fce7u,                        // lsr x7, x7, #32
        0xeb0300ffu,                        // cmp x7, x3
        0x54000168u,                        // b.hi 0x5c <miss>
        0xf8676848u,                        // ldr x8, [x2, x7]
        0x39000009u,                        // strb w9, [x0]
        0xf8001008u,                        // stur x8, [x0, #0x1]
        0x39000009u | ((width + 1) << 10),  // strb w9, [x0, width+1]
        0x3900000au | ((width + 2) << 10),  // strb w10, [x0, width+2]
        0x8b0b0084u,                        // add x4, x4, x11
        0x91000000u | ((width + 3) << 10),  // add x0, x0, width+3
        0x710004a5u,                        // subs w5, w5, #0x1
        0x54fffe01u,                        // b.ne 0x14 <loop>
        0xd65f03c0u,                        // ret
        0xd2800000u,                        // mov x0, #0x0
        0xd65f03c0u,                        // ret
    };

    DomJitBudget budget;
    page_.publish(budget, image.data(), sizeof(image));
  }
};

}  // namespace hosq::json::detail
#endif
