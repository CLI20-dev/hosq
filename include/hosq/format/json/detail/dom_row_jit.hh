#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

#include "hosq/format/json/detail/dom_key_jit.hh"

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS) && defined(__x86_64__)
#include "hosq/format/json/detail/dom_row_jit_x86.hh"
#endif

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::json::detail {

// A leaf kernel speculates into spare DOM slots. The reader publishes an
// entire object only after the kernel has matched and validated every field.
// Code receives input and output addresses at invocation. Learned key bytes
// are placed in immediate operands or a literal pool, never in opcodes.

class DomRowJit {
  using U = std::uint32_t;
  using Kernel = char* (*)(const void*, const char*, void*, U, const char*,
                           const void*);
  DomCodePage<DomRowJit> page_;
  unsigned misses_{};
  static constexpr unsigned page_bytes = DomCodePage<DomRowJit>::capacity;

#if !defined(__x86_64__)
  struct Emitter {
    // At most four guards and four literals per field. The largest kernel
    // uses at most 62 instructions per field plus the scalar fragments.
    static constexpr unsigned max_fields = 8;
    U* words{};
    unsigned size{};
    std::array<unsigned, 4 * std::size_t{max_fields} + 4> guards{};
    unsigned guard_count{};
    std::array<std::uint64_t, 4 * std::size_t{max_fields}> constants{};
    std::array<unsigned, 4 * std::size_t{max_fields}> constant_references{};
    unsigned constant_count{};

    void emit(U op) noexcept { words[size++] = op; }

    void guard(U opcode) noexcept {
      guards[guard_count++] = size;
      emit(opcode);
    }

    void literal(std::uint64_t value) noexcept {
      constants[constant_count] = value;
      constant_references[constant_count++] = size;
      emit(0x5800000au);  // ldr x10, pc-relative
    }

    void compare(std::uint64_t value, unsigned length,
                 unsigned offset) noexcept {
      emit(0xf8400009u | (offset << 12));  // ldur x9,[x0,#offset]
      literal(value);
      if (length == 8) {
        emit(0xeb0a013fu);  // cmp x9,x10
      } else {
        emit(0xca0a0129u);                             // eor x9,x9,x10
        emit(0xf240013fu | ((8 * length - 1) << 10));  // tst x9,low bits
      }
    }

    void match(std::uint64_t value, unsigned length, unsigned offset) noexcept {
      compare(value, length, offset);
      guard(0x54000001u);  // b.ne miss
    }

    void key_store(unsigned offset, unsigned key_len, unsigned attr,
                   unsigned prefix_len, unsigned index, bool permuted) noexcept {
      const unsigned node = permuted ? 16u : 2u;
      if (!permuted) emit(0x11000066u | ((2 * index) << 10));  // add w6,w3,#2*i
      emit(0x5280000bu | (attr << 5));     // mov w11,key attrs
      emit(0x5280000cu | (key_len << 5));  // mov w12,key length
      emit(0x4b04000du);                   // sub w13,w0,w4
      emit(0x110001adu |
           (prefix_len << 10));  // add w13,w13,#key body displacement
      emit(0x2900180bu | (node << 5) |
           ((offset / 4) << 15));  // stp w11,w6,[x2,#offset]
      emit(0x2900340cu | (node << 5) |
           (((offset + 8) / 4) << 15));  // stp w12,w13,[x2,#offset+8]
    }

    void value_store(unsigned offset, bool last, bool permuted) noexcept {
      const unsigned node = permuted ? 16u : 2u;
      if (permuted) {
        emit(0x4b0300d0u);  // sub w16,w6,w3
        emit(0x8b305050u);  // add x16,x2,w16,uxtw #4
      }
      if (last)
        emit(0x12800006u);  // mov w6,#-1
      else
        emit(0x110004c6u);  // add w6,w6,#1
      emit(0x2900180bu | (node << 5) |
           ((offset / 4) << 15));  // stp w11,w6,[x2,#offset]
      emit(0xf900000eu | (node << 5) |
           (((offset + 8) / 8) << 10));  // str x14,[x2,#offset+8]
    }

    void save_string(unsigned reg) noexcept {
      emit(0xcb2e400du);              // sub x13,x0,w14,uxtw
      emit(0x3cdfe1a0u | reg);        // ldur qN,[x13,#-2] (opening quote)
      emit(0x1e2701c0u | (reg + 1));  // fmov s(N+1),w14
    }

    void miss(bool batch) noexcept {
      for (unsigned i = 0; i < guard_count; ++i) {
        const unsigned at = guards[i];
        words[at] |= (size - at) << 5;
      }
      if (batch) {
        emit(0xaa1103e0u);  // mov x0,x17: end of last complete object
        emit(0x2a0803e1u);  // mov w1,w8: remaining slots
      } else {
        emit(0xaa1f03e0u);  // mov x0,xzr
      }
      emit(0xd65f00e0u);  // ret x7
    }

    void finish_literals() noexcept {
      if ((size & 1) != 0) emit(0);
      for (unsigned i = 0; i < constant_count; ++i) {
        const unsigned at = constant_references[i];
        words[at] |= (size - at) << 5;
        emit(static_cast<U>(constants[i]));
        emit(static_cast<U>(constants[i] >> 32));
      }
    }

    template <std::size_t N>
    auto append(const std::array<U, N>& fragment) noexcept -> unsigned {
      const unsigned offset = size;
      std::memcpy(words + size, fragment.data(), N * sizeof(U));
      size += N;
      return offset;
    }
  };

  // Position-independent scalar instruction fragments. The entry uses
  // x0 for the wire cursor, x1 for the last safe start address, x2 for the
  // first key output slot, w3 for its value index, x4 for the input base,
  // and x5 for the shared constants. The entry saves LR in x7. Each
  // fragment returns the separator address or null in x0 and produces
  // a node header in w11 and its 64-bit payload in x14. It preserves x1-x8
  // and x17. All used SIMD registers are caller-saved.
  static constexpr std::array<U, 34> integer{
      0xf9400009u,  // ldr	x9, [x0]
      0xb204c7eau,  // mov	x10, #0x3030303030303030 // =3472328296227680304
      0xcb0a012au,  // sub	x10, x9, x10
      0xf94004abu,  // ldr	x11, [x5, #0x8]
      0x8b0b012bu,  // add	x11, x9, x11
      0xaa0b014au,  // orr	x10, x10, x11
      0x9201c14au,  // and	x10, x10, #0x8080808080808080
      0xdac0014au,  // rbit	x10, x10
      0xdac0114au,  // clz	x10, x10
      0x121d0d4au,  // and	w10, w10, #0x78
      0x340002cau,  // cbz	w10, 0x80 <integer+0x80>
      0x7100215fu,  // cmp	w10, #0x8
      0x54000060u,  // b.eq	0x3c <integer+0x3c>
      0x72000d3fu,  // tst	w9, #0xf
      0x54000240u,  // b.eq	0x80 <integer+0x80>
      0x8b4a0c00u,  // add	x0, x0, x10, lsr #3
      0x4b0a03eau,  // neg	w10, w10
      0x9200cd29u,  // and	x9, x9, #0xf0f0f0f0f0f0f0f
      0x9aca2129u,  // lsl	x9, x9, x10
      0x5280014bu,  // mov	w11, #0xa               // =10
      0xd348fd2cu,  // lsr	x12, x9, #8
      0x9b0b3129u,  // madd	x9, x9, x11, x12
      0x92009d29u,  // and	x9, x9, #0xff00ff00ff00ff
      0x52800c8bu,  // mov	w11, #0x64              // =100
      0xd350fd2cu,  // lsr	x12, x9, #16
      0x9b0b3129u,  // madd	x9, x9, x11, x12
      0x92003d29u,  // and	x9, x9, #0xffff0000ffff
      0x5284e20bu,  // mov	w11, #0x2710            // =10000
      0xd360fd2cu,  // lsr	x12, x9, #32
      0x1b0b312eu,  // madd	w14, w9, w11, w12
      0x5280004bu,  // mov	w11, #0x2               // =2
      0xd65f03c0u,  // ret
      0xd2800000u,  // mov	x0, #0x0                // =0
      0xd65f03c0u,  // ret
  };
  static constexpr std::array<U, 102> decimal{
      0x39400009u,  // ldrb	w9, [x0]
      0x7100b53fu,  // cmp	w9, #0x2d
      0x1a9f17efu,  // cset	w15, eq
      0x8b0f0000u,  // add	x0, x0, x15
      0x38401409u,  // ldrb	w9, [x0], #0x1
      0x5100c12cu,  // sub	w12, w9, #0x30
      0x7100259fu,  // cmp	w12, #0x9
      0x54000868u,  // b.hi	0x1b0 <decimal+0x128>
      0x38401409u,  // ldrb	w9, [x0], #0x1
      0x7100b93fu,  // cmp	w9, #0x2e
      0x54000220u,  // b.eq	0xf4 <decimal+0x6c>
      0x340007ecu,  // cbz	w12, 0x1b0 <decimal+0x128>
      0x52800150u,  // mov	w16, #0xa               // =10
      0x5100c129u,  // sub	w9, w9, #0x30
      0x7100253fu,  // cmp	w9, #0x9
      0x54000768u,  // b.hi	0x1b0 <decimal+0x128>
      0x1b10258cu,  // madd	w12, w12, w16, w9
      0x38401409u,  // ldrb	w9, [x0], #0x1
      0x7100b93fu,  // cmp	w9, #0x2e
      0x54000100u,  // b.eq	0xf4 <decimal+0x6c>
      0x5100c129u,  // sub	w9, w9, #0x30
      0x7100253fu,  // cmp	w9, #0x9
      0x54000688u,  // b.hi	0x1b0 <decimal+0x128>
      0x1b10258cu,  // madd	w12, w12, w16, w9
      0x38401409u,  // ldrb	w9, [x0], #0x1
      0x7100b93fu,  // cmp	w9, #0x2e
      0x54000601u,  // b.ne	0x1b0 <decimal+0x128>
      0xb9400009u,  // ldr	w9, [x0]
      0x3204c7eau,  // mov	w10, #0x30303030        // =808464432
      0x4b0a012au,  // sub	w10, w9, w10
      0xb94008abu,  // ldr	w11, [x5, #0x8]
      0x0b0b012bu,  // add	w11, w9, w11
      0x2a0b014au,  // orr	w10, w10, w11
      0x7201c15fu,  // tst	w10, #0x80808080
      0x54000541u,  // b.ne short_digits
      0x1200cd29u,  // and	w9, w9, #0xf0f0f0f
      0x5280014bu,  // mov	w11, #0xa               // =10
      0x53087d2au,  // lsr	w10, w9, #8
      0x1b0b2929u,  // madd	w9, w9, w11, w10
      0x12009d29u,  // and	w9, w9, #0xff00ff
      0x52800c8bu,  // mov	w11, #0x64              // =100
      0x1b0b7d2du,  // mul	w13, w9, w11
      0x53003dadu,  // uxth	w13, w13
      0x0b4941adu,  // add	w13, w13, w9, lsr #16
      0x1b0b7dadu,  // mul	w13, w13, w11
      0x39401009u,  // ldrb	w9, [x0, #0x4]
      0x3940140au,  // ldrb	w10, [x0, #0x5]
      0x91001000u,  // add	x0, x0, #0x4
      0x5100c129u,  // sub	w9, w9, #0x30
      0x7100293fu,  // cmp	w9, #0xa
      0x54000122u,  // b.hs	0x174 <decimal+0xec>
      0x5280014bu,  // mov	w11, #0xa               // =10
      0x1b0b352du,  // madd	w13, w9, w11, w13
      0x91000400u,  // add	x0, x0, #0x1
      0x5100c14au,  // sub	w10, w10, #0x30
      0x7100295fu,  // cmp	w10, #0xa
      0x54000062u,  // b.hs	0x174 <decimal+0xec>
      0x0b0a01adu,  // add	w13, w13, w10
      0x91000400u,  // add	x0, x0, #0x1
      // combine: w12 is the integral part, w13 the millionths.
      0x52884810u,  // mov	w16, #0x4240            // =16960
      0x72a001f0u,  // movk	w16, #0xf, lsl #16
      0x1b10358eu,  // madd	w14, w12, w16, w13
      0x1e6301c0u,  // ucvtf	d0, w14
      0xfd4000a1u,  // ldr	d1, [x5]
      0x1e611800u,  // fdiv	d0, d0, d1
      0x1e614001u,  // fneg	d1, d0
      0x710001ffu,  // cmp	w15, #0x0
      0x1e610c00u,  // fcsel	d0, d0, d1, eq
      0x710fa1dfu,  // cmp	w14, #0x3e8
      0x1a9f37ebu,  // cset	w11, hs
      0x53185d6bu,  // lsl	w11, w11, #8
      0x321e016bu,  // orr	w11, w11, #0x4
      0x9e66000eu,  // fmov	x14, d0
      0xd65f03c0u,  // ret
      0xd2800000u,  // mov	x0, #0x0                // =0
      0xd65f03c0u,  // ret
      // short_digits: require one digit, then scale 1-3 digits to millionths.
      0x3940000du,  // ldrb w13, [x0]
      0x5100c1adu,  // sub w13, w13, #48
      0x710025bfu,  // cmp w13, #9
      0x54ffff68u,  // b.hi miss
      0x91000400u,  // add x0, x0, #1
      0x5280014bu,  // mov w11, #10
      0x39400009u,  // ldrb w9, [x0]
      0x5100c129u,  // sub w9, w9, #48
      0x7100253fu,  // cmp w9, #9
      0x54000168u,  // b.hi one
      0x1b0b25adu,  // madd w13, w13, w11, w9
      0x91000400u,  // add x0, x0, #1
      0x39400009u,  // ldrb w9, [x0]
      0x5100c129u,  // sub w9, w9, #48
      0x7100253fu,  // cmp w9, #9
      0x54000108u,  // b.hi two
      0x1b0b25adu,  // madd w13, w13, w11, w9
      0x91000400u,  // add x0, x0, #1
      0x52807d0au,  // mov w10, #1000
      0x14000005u,  // b scale
      0x5290d40au,  // mov w10, #34464
      0x72a0002au,  // movk w10, #1, lsl #16
      0x14000002u,  // b scale
      0x5284e20au,  // mov w10, #10000
      0x1b0a7dadu,  // mul w13, w13, w10
      0x17ffffd6u,  // b combine
  };
  static constexpr std::array<U, 4> init{
      0x4f01e450u,  // movi	v16.16b, #0x22
      0x4f02e791u,  // movi	v17.16b, #0x5c
      0x4f01e412u,  // movi	v18.16b, #0x20
      0x4f03e7d3u,  // movi	v19.16b, #0x7e
  };
  static constexpr std::array<U, 75> string{
      0x38401409u,  // ldrb	w9, [x0], #0x1
      0x7100893fu,  // cmp	w9, #0x22
      0x540008e1u,  // b.ne	0x2ec <string+0x124>
      0xaa0003edu,  // mov	x13, x0
      0x3dc00004u,  // ldr	q4, [x0]
      0x6e308c85u,  // cmeq	v5.16b, v4.16b, v16.16b
      0x6e318c86u,  // cmeq	v6.16b, v4.16b, v17.16b
      0x6e243647u,  // cmhi	v7.16b, v18.16b, v4.16b
      0x6e333484u,  // cmhi	v4.16b, v4.16b, v19.16b
      0x4ea61ca5u,  // orr	v5.16b, v5.16b, v6.16b
      0x4ea71c84u,  // orr	v4.16b, v4.16b, v7.16b
      0x4ea51c84u,  // orr	v4.16b, v4.16b, v5.16b
      0x0f0c8484u,  // shrn	v4.8b, v4.8h, #0x4
      0x9e660089u,  // fmov	x9, d4
      0xb50000a9u,  // cbnz	x9, 0x214 <string+0x4c>
      0x91004000u,  // add	x0, x0, #0x10
      0xeb01001fu,  // cmp	x0, x1
      0x54fffe69u,  // b.ls	0x1d8 <string+0x10>
      0x14000037u,  // b	0x2ec <string+0x124>
      0xdac00129u,  // rbit	x9, x9
      0xdac01129u,  // clz	x9, x9
      0x8b490800u,  // add	x0, x0, x9, lsr #2
      0x38401409u,  // ldrb	w9, [x0], #0x1
      0x7100893fu,  // cmp	w9, #0x22
      0x540000c1u,  // b.ne	0x240 <string+0x78>
      0x4b0d000eu,  // sub	w14, w0, w13
      0x510005ceu,  // sub	w14, w14, #0x1
      0x4b0401adu,  // sub	w13, w13, w4
      0xaa0d81ceu,  // orr	x14, x14, x13, lsl #32
      0xd65f03c0u,  // ret
      0x7103093fu,  // cmp	w9, #0xc2
      0x54000543u,  // b.lo	0x2ec <string+0x124>
      0x3940000cu,  // ldrb	w12, [x0]
      0x121a058eu,  // and	w14, w12, #0xc0
      0x710201dfu,  // cmp	w14, #0x80
      0x540004c1u,  // b.ne	0x2ec <string+0x124>
      0x7103813fu,  // cmp	w9, #0xe0
      0x54000062u,  // b.hs	0x268 <string+0xa0>
      0x91000400u,  // add	x0, x0, #0x1
      0x14000020u,  // b	0x2e4 <string+0x11c>
      0x7103d13fu,  // cmp	w9, #0xf4
      0x54000408u,  // b.hi	0x2ec <string+0x124>
      0x3940040eu,  // ldrb	w14, [x0, #0x1]
      0x121a05ceu,  // and	w14, w14, #0xc0
      0x710201dfu,  // cmp	w14, #0x80
      0x54000381u,  // b.ne	0x2ec <string+0x124>
      0x7103c13fu,  // cmp	w9, #0xf0
      0x54000162u,  // b.hs	0x2b0 <string+0xe8>
      0x7103813fu,  // cmp	w9, #0xe0
      0x54000061u,  // b.ne	0x298 <string+0xd0>
      0x7102819fu,  // cmp	w12, #0xa0
      0x540002c3u,  // b.lo	0x2ec <string+0x124>
      0x7103b53fu,  // cmp	w9, #0xed
      0x54000061u,  // b.ne	0x2a8 <string+0xe0>
      0x7102819fu,  // cmp	w12, #0xa0
      0x54000242u,  // b.hs	0x2ec <string+0x124>
      0x91000800u,  // add	x0, x0, #0x2
      0x1400000eu,  // b	0x2e4 <string+0x11c>
      0x3940080eu,  // ldrb	w14, [x0, #0x2]
      0x121a05ceu,  // and	w14, w14, #0xc0
      0x710201dfu,  // cmp	w14, #0x80
      0x54000181u,  // b.ne	0x2ec <string+0x124>
      0x7103c13fu,  // cmp	w9, #0xf0
      0x54000061u,  // b.ne	0x2d0 <string+0x108>
      0x7102419fu,  // cmp	w12, #0x90
      0x54000103u,  // b.lo	0x2ec <string+0x124>
      0x7103d13fu,  // cmp	w9, #0xf4
      0x54000061u,  // b.ne	0x2e0 <string+0x118>
      0x7102419fu,  // cmp	w12, #0x90
      0x54000082u,  // b.hs	0x2ec <string+0x124>
      0x91000c00u,  // add	x0, x0, #0x3
      0xeb01001fu,  // cmp	x0, x1
      0x54fff789u,  // b.ls	0x1d8 <string+0x10>
      0xd2800000u,  // mov	x0, #0x0                // =0
      0xd65f03c0u,  // ret
  };
#endif

 public:
  // One full key plus a SIMD string block and UTF-8 continuation check
  // can read past the current cursor. The reader provides this much actual
  // remaining input, independent of ownership and physical padding.
  static constexpr unsigned safe_tail_bytes = 48;

  DomRowJit() = default;
  DomRowJit(const DomRowJit&) = delete;
  auto operator=(const DomRowJit&) -> DomRowJit& = delete;
  DomRowJit(DomRowJit&&) = delete;
  auto operator=(DomRowJit&&) -> DomRowJit& = delete;

  static constexpr unsigned training_rows = 16;

  static auto worthwhile(unsigned rows, const char* start, const char* cursor,
                         const char* end) noexcept -> bool {
    constexpr unsigned target_rows = 1024;
    return rows == training_rows && end - cursor >= 65536 &&
           static_cast<std::uint64_t>(end - cursor) * training_rows >=
               static_cast<std::uint64_t>(cursor - start) * target_rows;
  }

 private:
  struct Constant {
    std::uint64_t wire{};
    std::uint64_t bits{};
    unsigned size{};
    // Zero means no register. A field can reuse the previous row's value
    // or the preceding field, and supply a value to the next field.
    unsigned read{}, save{};
  };

 public:
  // The reader has committed training_rows consecutive fixed-order scalar
  // objects. Each occupies one container and two nodes per field.
  template <class Member, class Node>
  auto prepare_ordered(const Member* members, unsigned count, unsigned hint,
                       const Node* last, const char* base,
                       const char* cursor) noexcept -> bool {
#if defined(__aarch64__)
    if (count < 4 || count > 8) return false;
    using Kind = decltype(members->kind);
    std::array<Constant, 8> constants{};
    unsigned varying_strings = 0;
    const auto stride = 1 + 2 * count;
    for (unsigned i = 0; i < count; ++i) {
      const auto& member = members[i];
      const bool text = member.kind == Kind::String;
      if (!text && member.kind != Kind::Int64) continue;
      const auto* value = last + 2 + 2 * i;
      // Key offsets point just past the opening quote. Exclude the comma
      // before the next key or the closing brace after the last value.
      const char* start = base + value[-1].offset() - 1 + member.length;
      const char* stop =
          i + 1 == count ? cursor - 1 : base + value[1].offset() - 2;
      const auto len = stop - start;
      bool stable = len >= 1 && len <= 8 &&
                    (!text || (value->aux == hint && value->count + 2 == len));
      unsigned negatives = 0;
      for (unsigned r = 0; r < training_rows; ++r) {
        const auto* prev = value - r * stride;
        const char* wire = base + prev[-1].offset() - 1 + member.length;
        // Include the delimiter so a common prefix is not a match.
        if (stable &&
            std::memcmp(wire, start, static_cast<unsigned>(len) + 1) != 0)
          stable = false;
        if (!text && *wire == '-') ++negatives;
      }
      if (stable) {
        auto& c = constants[i];
        c.size = static_cast<unsigned>(len);
        c.bits = value->bits();
        std::memcpy(&c.wire, start, c.size);
      } else if (text) {
        ++varying_strings;
      } else if (negatives >= training_rows / 2) {
        // The general ARM64 integer fragment only accepts unsigned digits.
        return false;
      }
    }
    // v20..v31 hold up to six pairs of (quoted bytes, payload length).
    // The training window selects comparisons only. Each new spelling must
    // match a fully validated string including both quotes, or be decoded.
    unsigned reg = 20;
    for (unsigned i = 0; i < count && reg < 32; ++i) {
      if (members[i].kind != Kind::String) continue;
      unsigned prev_hits = 0, peer_hits = 0;
      for (unsigned r = 0; r < training_rows; ++r) {
        const auto* v = last + 2 + 2 * i - r * stride;
        if (v->count > 14 || v->aux != hint) continue;
        auto same = [&](const Node* x) {
          return x->aux == hint && x->count == v->count &&
                 std::memcmp(base + x->offset(), base + v->offset(), v->count) ==
                     0;
        };
        if (r + 1 < training_rows && same(v - stride)) ++prev_hits;
        if (i && members[i - 1].kind == Kind::String && same(v - 2)) ++peer_hits;
      }
      if (prev_hits >= 10) {
        constants[i].save = constants[i].read = reg;
        reg += 2;
      } else if (i && peer_hits >= 10 && !constants[i - 1].save) {
        constants[i - 1].save = constants[i].read = reg;
        reg += 2;
      }
    }
    // String-heavy variable rows favor the ordinary scanner.
    if (varying_strings * 2 > count) return false;
    return emit_row(members, count, hint, false, constants.data());
#else
    (void)last;
    (void)base;
    (void)cursor;
    return prepare(members, count, hint);
#endif
  }

  template <class Member>
  auto prepare(const Member* members, unsigned count, unsigned string_hint,
               bool permuted = false) noexcept -> bool {
    return emit_row(members, count, string_hint, permuted, nullptr);
  }

 private:
  template <class Member>
  auto emit_row(const Member* members, unsigned count, unsigned string_hint,
                bool permuted,
                [[maybe_unused]] const Constant* constants) noexcept -> bool {
    using Kind = decltype(members->kind);
    static_assert(static_cast<unsigned>(Kind::Int64) == 2);
    static_assert(static_cast<unsigned>(Kind::Double) == 4);
    static_assert(static_cast<unsigned>(Kind::String) == 5);
#if !defined(__x86_64__)
    static_assert((8 * 62 + 80 + integer.size() + decimal.size() + init.size() +
                   string.size() + 8 * std::size_t{8}) *
                      sizeof(U) <=
                  page_bytes);
#endif
    const unsigned string_attr =
        static_cast<unsigned>(Kind::String) | (string_hint << 8);
    // Only repeated scalar shapes with enough work to amortize publication.
    if (count < 4 || count > 8) return false;
    for (unsigned i = 0; i < count; ++i) {
      const auto kind = members[i].kind;
      if (kind != Kind::Int64 && kind != Kind::Uint64 && kind != Kind::Double &&
          kind != Kind::String)
        return false;
      const unsigned prepend = !permuted && i != 0;
      if (members[i].length < 4 || members[i].length > 16u - prepend)
        return false;
    }
    std::array<U, page_bytes / sizeof(U)> image;
    void* page = image.data();
#if defined(__x86_64__)
    const auto code_bytes =
        DomRowJitX86::emit(page, members, count, string_attr, permuted);
#else
    Emitter e{.words = static_cast<U*>(page)};
    e.emit(0xd503245fu);  // bti c
    e.emit(0xaa1e03e7u);  // mov x7,x30
    e.append(init);
    if (permuted) e.emit(0xaa0003e8u);  // mov x8,x0 (the spans)
    // x8 counts remaining complete rows in the slab. x17 is the cursor
    // after the last committed row, or null before the first success.
    const bool batch = constants != nullptr && !permuted;
    if (batch) {
      e.emit(0x52800209u);  // mov w9,16: impossible cached length
      for (unsigned i = 0; i < count; ++i)
        if (constants[i].read) {
          const auto reg = constants[i].read;
          e.emit(0x1e270120u | (reg + 1));  // fmov sN,w9
          e.emit(0x4f00e400u | reg);        // movi vN.16b,#0
        }
      e.emit(0x2a0603e8u);  // mov w8,w6
      e.emit(0xaa1f03f1u);  // mov x17,xzr
    }
    const unsigned loop = e.size;
    std::array<unsigned, 8> calls{};
    for (unsigned i = 0; i < count; ++i) {
      const auto& m = members[i];
      const unsigned prepend = !permuted && i != 0;
      const auto length = m.length + prepend;
      const auto low = prepend ? (m.prefix << 8) | ',' : m.prefix;
      const auto high = prepend ? (m.suffix << 8) | (m.prefix >> 56) : m.suffix;
      if (permuted) {
        e.emit(0xa9404500u | ((3 * i) << 15));  // ldp x0,x17,[x8,#24*i]
      }
      e.emit(0xeb01001fu);   // cmp x0,x1
      e.guard(0x54000008u);  // b.hi miss
      e.match(low, std::min(length, 8u), 0);
      if (length > 8) {
        // Overlap the second load with the first to cover exactly the key.
        const unsigned offset = length - 8;
        const auto tail =
            offset == 8 ? high
                        : (low >> (8 * offset)) | (high << (8 * (8 - offset)));
        e.match(tail, 8, offset);
      }
      if (permuted) {
        e.emit(0xb940010cu | ((6 * i + 4) << 10));  // ldr w12,[x8,#24*i+16]
        e.emit(0x8b0c1450u);                        // add x16,x2,x12,lsl #5
        e.emit(0x0b0c0466u);                        // add w6,w3,w12,lsl #1
      }
      e.key_store(permuted ? 0 : 32 * i, m.key_len, string_attr, 1 + prepend, i,
                  permuted);
      e.emit(0x91000000u | (length << 10));  // add x0,x0,#length
      // Match the entire validated spelling. The next key or closing
      // brace checks the delimiter. Always use the current string offset.
      unsigned done = 0;
      if (batch && constants[i].read) {
        // Compare both quotes and all validated payload bytes. A longer
        // string cannot fit in a vector and takes the ordinary decoder.
        const auto reg = constants[i].read;
        e.emit(0x3dc00004u);                     // ldr q4, [x0]
        e.emit(0x6e201c85u | (reg << 16));       // eor v5.16b, v4.16b, vN.16b
        e.emit(0x4e2098a5u);                     // cmeq v5.16b, v5.16b, #0
        e.emit(0x6e2058a5u);                     // mvn v5.16b, v5.16b
        e.emit(0x0f0c84a5u);                     // shrn v5.8b, v5.8h, #4
        e.emit(0x9e6600a9u);                     // fmov x9, d5
        e.emit(0xdac00129u);                     // rbit x9, x9
        e.emit(0xdac01129u);                     // clz x9, x9
        e.emit(0x53027d29u);                     // lsr w9, w9, #2
        e.emit(0x1e26000eu | ((reg + 1) << 5));  // fmov w14, s(N+1)
        e.emit(0x110009cau);                     // add w10, w14, #2
        e.emit(0x6b09015fu);                     // cmp w10, w9
        const auto slow = e.size;
        e.emit(0);
        e.emit(0x4b04000du);  // sub w13, w0, w4
        e.emit(0x110005adu);  // add w13, w13, #1
        e.emit(0xaa0d81ceu);  // orr x14, x14, x13, lsl #32
        e.emit(0x8b0a0000u);  // add x0, x0, x10
        done = e.size;
        e.emit(0);
        e.words[slow] = 0x54000008u | ((e.size - slow) << 5);  // b.hi decode
      } else if (constants && constants[i].size) {
        const auto& c = constants[i];
        if (m.kind == Kind::String) {
          // A category can change after training. Decode that field in
          // place instead of discarding the specialization for other fields.
          e.compare(c.wire, c.size, 0);
          const auto slow = e.size;
          e.emit(0);
          e.emit(0x4b04000du);                        // sub w13,w0,w4
          e.emit(0x110005adu);                        // add w13,w13,#1
          e.emit(0x5280000eu | ((c.size - 2) << 5));  // mov w14,length
          e.emit(0xaa0d81ceu);                        // orr x14,x14,x13,lsl #32
          e.emit(0x91000000u | (c.size << 10));
          done = e.size;
          e.emit(0);
          e.words[slow] = 0x54000001u | ((e.size - slow) << 5);  // b.ne decode
        } else {
          e.match(c.wire, c.size, 0);
          e.literal(c.bits);
          e.emit(0xaa0a03eeu);  // mov x14,x10
          e.emit(0x5280004bu);  // mov w11,#2 (Int64)
          e.emit(0x91000000u | (c.size << 10));
          e.value_store(32 * i + 16, i + 1 == count, false);
          continue;
        }
      }
      calls[i] = e.size;
      e.emit(0);
      if (permuted) {
        e.emit(0xeb11001fu);   // cmp x0,x17
        e.guard(0x54000001u);  // b.ne miss
      } else {
        e.guard(0xb4000000u);  // cbz x0,miss
      }
      // Refresh a previous-row cache on a miss only. A peer needs the
      // current spelling on both the fast and ordinary paths.
      if (batch && constants[i].save && constants[i].save == constants[i].read)
        e.save_string(constants[i].save);
      if (done) e.words[done] = 0x14000000u | (e.size - done);  // b store
      if (batch && constants[i].save && constants[i].save != constants[i].read)
        e.save_string(constants[i].save);
      if (m.kind == Kind::String)
        e.emit(0x5280000bu | (string_attr << 5));  // mov w11,string attrs
      e.value_store(permuted ? 16 : 32 * i + 16, !permuted && i + 1 == count,
                    permuted);
    }
    if (!permuted) {
      e.emit(0x38401409u);  // ldrb w9,[x0],#1
      e.emit(0x7101f53fu);  // cmp w9,#125
      e.guard(0x54000001u);
    }
    if (batch) {
      // Only complete objects consume capacity. The caller can resume at
      // the last committed delimiter if any field in the next row fails.
      static_assert(static_cast<unsigned>(Kind::Object) == 8);
      const auto stride = 1 + 2 * count;
      e.emit(0x52800109u);  // mov w9,#Object
      e.emit(0x72a00009u | ((stride - 2) << 5));  // movk w9,distance,lsl #16
      e.emit(0x1100006au | ((stride - 2) << 10));  // add w10,w3,#stride-2
      e.emit(0x5280000bu | (count << 5));          // mov w11,count
      e.emit(0x5100046cu);                         // sub w12,w3,#1
      e.emit(0x293e2849u);                         // stp w9,w10,[x2,#-16]
      e.emit(0x293f304bu);                         // stp w11,w12,[x2,#-8]
      e.emit(0xaa0003f1u);                         // mov x17,x0
      e.emit(0x91000042u | (stride << 14));        // add x2,x2,#16*stride
      e.emit(0x11000063u | (stride << 10));        // add w3,w3,#stride
      e.emit(0x71000508u);                         // subs w8,w8,#1
      e.guard(0x54000000u);                        // b.eq exit
      e.emit(0xeb01001fu);                         // cmp x0,x1
      e.guard(0x54000008u);                        // b.hi exit
      e.emit(0x79400009u);                         // ldrh w9,[x0]
      e.emit(0x528f658au);                         // mov w10,#0x7b2c
      e.emit(0x6b0a013fu);                         // cmp w9,w10
      e.emit(0x91000800u);                         // add x0,x0,#2
      e.emit(0x54000000u | (((loop - e.size) & 0x7ffffu) << 5));  // b.eq loop
    } else {
      e.emit(0xd65f00e0u);  // ret x7
    }
    e.miss(batch);
    const auto integer_start = e.append(integer);
    const auto decimal_start = e.append(decimal);
    const auto string_start = e.append(string);
    for (unsigned i = 0; i < count; ++i) {
      if (!calls[i]) continue;
      const auto kind = members[i].kind;
      const unsigned to = kind == Kind::String   ? string_start
                          : kind == Kind::Double ? decimal_start
                                                 : integer_start;
      e.words[calls[i]] = 0x94000000u | (to - calls[i]);
    }
    e.finish_literals();
    const auto code_bytes = e.size * sizeof(U);
#endif
    return page_.publish(page, code_bytes);
  }

 public:
#if defined(__aarch64__)
  // AArch64 returns this pair in x0 and x1. Only prepare_ordered emits
  // this entry. The single-row and permuted matchers keep their original ABI.
  struct Progress {
    char* next;
    std::uint64_t remaining;
  };

#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  auto try_batch(const void* wire, const char* safe, void* nodes, U index,
                 const char* base, U limit) noexcept -> Progress {
    if (misses_ >= 8 || !limit) return {nullptr, limit};
    using Batch = Progress (*)(const void*, const char*, void*, U, const char*,
                               const void*, U);
    static constexpr std::array constants{
        std::bit_cast<std::uint64_t>(1000000.0),
        std::uint64_t{0x4646464646464646}};
    const auto done = reinterpret_cast<Batch>(page_.get())(
        wire, safe, nodes, index, base, constants.data(), limit);
    misses_ = done.next ? 0 : misses_ + 1;
    return done;
  }
#endif

  // A stable key sequence can still contain values the kernel cannot
  // decode. Bound repeated speculation on such a run of records.
  auto try_row(const void* wire, const char* safe, void* nodes, U index,
               const char* base) noexcept -> char* {
    if (misses_ >= 8) return nullptr;
    auto* next = run(wire, safe, nodes, index, base);
    misses_ = next ? 0 : misses_ + 1;
    return next;
  }

#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
  auto run(const void* wire, const char* safe, void* nodes, U index,
           const char* base) const noexcept -> char* {
#if defined(__x86_64__)
    const auto& constants = DomRowJitX86::constants;
#else
    static constexpr auto million = std::bit_cast<std::uint64_t>(1000000.0);
    static constexpr std::array constants{million,
                                          std::uint64_t{0x4646464646464646}};
#endif
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<Kernel>(page_.get())(wire, safe, nodes, index, base,
                                                 constants.data());
  }
};

}  // namespace hosq::json::detail
#endif
