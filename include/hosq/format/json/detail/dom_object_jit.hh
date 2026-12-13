#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

#include "hosq/dom.hh"
#include "hosq/format/json/detail/dom_row_jit.hh"

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS) && \
    (defined(__aarch64__) || (defined(__x86_64__) && HOSQ_X86_AVX2_AVAILABLE))
/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::json::detail {

// One document-local scalar run. The input before this run (including
// any nested child) is parsed normally. Only the observed key grammar
// lives here. No wire bytes or addresses are embedded in instructions.
class DomObjectJit {
  using Node = ::hosq::detail::DomNode;
  using U = std::uint32_t;
#if defined(__x86_64__)
  using Emitter = DomRowJitX86::Emitter;
  using Byte = std::uint8_t;
#else
  using Emitter = DomRowJit::Emitter;
#endif
  static constexpr U min_fields = 12;
  static constexpr U max_fields = 32;
  static constexpr U max_wire = 56;

  // Allow up to 18 bytes of indentation, 56 key bytes and an 8-byte
  // scalar load. The indexed string fragment handles longer strings
  // with its own check against this same conservative limit.
  struct Match {
    char* after;
    std::uint64_t fields;
  };

  using Kernel = Match (*)(const void*, const char*, void*, U, const char*,
                           const void*, const std::uint64_t*, std::uint64_t);
  static constexpr U tail = 112;
  static constexpr U hint = ::hosq::detail::kDomPlainJsonString;
  static constexpr U text = static_cast<U>(DomKind::String) | (hint << 8);
  static_assert(sizeof(Node) == 16 && static_cast<U>(DomKind::Bool) == 1 &&
                static_cast<U>(DomKind::Null) == 0 &&
                static_cast<U>(DomKind::Int64) == 2);
#if defined(__x86_64__)
  struct Second {};

  DomCodePage<DomObjectJit> page_;
  DomCodePage<Second> other_page_;
#else
  DomCodePage<DomObjectJit, true> page_;
#endif
  DomObjectJit* owner_{};
  void* entry_{};
  U skip_{}, size_{}, attempts_{}, misses_{};
  bool finished_{}, has_split_{};
  U pause_{};
  std::uint64_t first_{};
  std::uint64_t mask_{};
  U previous_{}, previous_count_{}, previous_skip_{}, visits_{},
      repeated_width_{};
  // Up to four overlapping 16-byte chunks and one alignment word. The
  // scalar fragments also expect the fixed numeric constants at 0 and 1.
  static constexpr U words_per_key = 1 + 2 * ((max_wire + 15) / 16);
  static_assert(max_wire <= 64 && words_per_key <= 9);
  alignas(16) std::array<std::uint64_t, DomRowJit::fixed.size() +
                                            words_per_key * max_fields> data_;

  static auto space(char c) -> bool {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t';
  }

#if defined(__x86_64__)
  // SysV x86-64 scalar helpers. RDI advances, RDX is the output cursor,
  // RBX holds the stop bitmap, R12 the checkpoint, R14 the next sibling.
  // Internal helpers return a null cursor on a miss.
  static_assert(text == 261 && ::hosq::detail::kDomDeferredString == 2);
  // clang-format off
  static constexpr std::array<Byte, 429> decoder{
    0x81, 0x3f, 0x6e, 0x75, 0x6c, 0x6c, // cmp dword ptr [rdi], 0x6c6c756e
    0x75, 0x0e, // jne 0x16 <other>
    0x48, 0x83, 0xc7, 0x04, // add rdi, 0x4
    0x31, 0xc0, // xor eax, eax
    0x45, 0x31, 0xd2, // xor r10d, r10d
    0xe9, 0x5e, 0x01, 0x00, 0x00, // jmp 0x174 <store>
    0x80, 0x3f, 0x22, // cmp byte ptr [rdi], 0x22
    0x74, 0x72, // je 0x8d <string>
    0x45, 0x31, 0xed, // xor r13d, r13d
    0x80, 0x3f, 0x2d, // cmp byte ptr [rdi], 0x2d
    0x41, 0x0f, 0x94, 0xc5, // sete r13b
    0x4c, 0x01, 0xef, // add rdi, r13
    0x0f, 0xb6, 0x07, // movzx eax, byte ptr [rdi]
    0x83, 0xe8, 0x30, // sub eax, 0x30
    0x83, 0xf8, 0x09, // cmp eax, 0x9
    0x0f, 0x87, 0x54, 0x01, 0x00, 0x00, // ja 0x18b <fail>
    0x48, 0xff, 0xc7, // inc rdi
    0x85, 0xc0, // test eax, eax
    0x75, 0x0b, // jne 0x49 <digits>
    0x45, 0x85, 0xed, // test r13d, r13d
    0x0f, 0x85, 0x44, 0x01, 0x00, 0x00, // jne 0x18b <fail>
    0xeb, 0x39, // jmp 0x82 <number>
    0xb9, 0x12, 0x00, 0x00, 0x00, // mov ecx, 0x12
    0x44, 0x0f, 0xb6, 0x1f, // movzx r11d, byte ptr [rdi]
    0x41, 0x83, 0xeb, 0x30, // sub r11d, 0x30
    0x41, 0x83, 0xfb, 0x09, // cmp r11d, 0x9
    0x77, 0x15, // ja 0x71 <sign>
    0xff, 0xc9, // dec ecx
    0x0f, 0x88, 0x27, 0x01, 0x00, 0x00, // js 0x18b <fail>
    0x48, 0x8d, 0x04, 0x80, // lea rax, [rax + 4*rax]
    0x49, 0x8d, 0x04, 0x43, // lea rax, [r11 + 2*rax]
    0x48, 0xff, 0xc7, // inc rdi
    0xeb, 0xdd, // jmp 0x4e <digit>
    0x48, 0x85, 0xc0, // test rax, rax
    0x0f, 0x88, 0x11, 0x01, 0x00, 0x00, // js 0x18b <fail>
    0x45, 0x85, 0xed, // test r13d, r13d
    0x74, 0x03, // je 0x82 <number>
    0x48, 0xf7, 0xd8, // neg rax
    0x41, 0xba, 0x02, 0x00, 0x00, 0x00, // mov r10d, 0x2
    0xe9, 0xe7, 0x00, 0x00, 0x00, // jmp 0x174 <store>
    0x80, 0x3f, 0x22, // cmp byte ptr [rdi], 0x22
    0x0f, 0x85, 0xf5, 0x00, 0x00, 0x00, // jne 0x18b <fail>
    0x48, 0xff, 0xc7, // inc rdi
    0x49, 0x89, 0xfb, // mov r11, rdi
    0x4d, 0x29, 0xc3, // sub r11, r8
    0x4c, 0x89, 0xd8, // mov rax, r11
    0x45, 0x31, 0xed, // xor r13d, r13d
    0x89, 0xc1, // mov ecx, eax
    0xc1, 0xe9, 0x03, // shr ecx, 0x3
    0x4c, 0x8b, 0x14, 0x0b, // mov r10, qword ptr [rbx + rcx]
    0x89, 0xc1, // mov ecx, eax
    0x83, 0xe1, 0x07, // and ecx, 0x7
    0x49, 0xd3, 0xea, // shr r10, cl
    0x4d, 0x85, 0xd2, // test r10, r10
    0x75, 0x11, // jne 0xcc <mark>
    0x83, 0xc0, 0x39, // add eax, 0x39
    0x49, 0x8d, 0x3c, 0x00, // lea rdi, [r8 + rax]
    0x48, 0x39, 0xf7, // cmp rdi, rsi
    0x76, 0xde, // jbe 0xa5 <scan>
    0xe9, 0xbf, 0x00, 0x00, 0x00, // jmp 0x18b <fail>
    0x4d, 0x0f, 0xbc, 0xd2, // bsf r10, r10
    0x4c, 0x01, 0xd0, // add rax, r10
    0x49, 0x8d, 0x3c, 0x00, // lea rdi, [r8 + rax]
    0x80, 0x3f, 0x22, // cmp byte ptr [rdi], 0x22
    0x74, 0x46, // je 0x122 <finished>
    0x80, 0x3f, 0x5c, // cmp byte ptr [rdi], 0x5c
    0x0f, 0x85, 0xa6, 0x00, 0x00, 0x00, // jne 0x18b <fail>
    0x48, 0x39, 0xf7, // cmp rdi, rsi
    0x0f, 0x87, 0x9d, 0x00, 0x00, 0x00, // ja 0x18b <fail>
    0x0f, 0xb6, 0x4f, 0x01, // movzx ecx, byte ptr [rdi + 0x1]
    0x80, 0xf9, 0x22, // cmp cl, 0x22
    0x74, 0x23, // je 0x11a <escaped>
    0x80, 0xf9, 0x5c, // cmp cl, 0x5c
    0x74, 0x1e, // je 0x11a <escaped>
    0x80, 0xf9, 0x2f, // cmp cl, 0x2f
    0x74, 0x19, // je 0x11a <escaped>
    0x80, 0xf9, 0x62, // cmp cl, 0x62
    0x74, 0x14, // je 0x11a <escaped>
    0x80, 0xf9, 0x66, // cmp cl, 0x66
    0x74, 0x0f, // je 0x11a <escaped>
    0x80, 0xf9, 0x6e, // cmp cl, 0x6e
    0x74, 0x0a, // je 0x11a <escaped>
    0x80, 0xf9, 0x72, // cmp cl, 0x72
    0x74, 0x05, // je 0x11a <escaped>
    0x80, 0xf9, 0x74, // cmp cl, 0x74
    0x75, 0x71, // jne 0x18b <fail>
    0x83, 0xc0, 0x02, // add eax, 0x2
    0x41, 0xff, 0xc5, // inc r13d
    0xeb, 0x9c, // jmp 0xbe <check>
    0x48, 0xff, 0xc7, // inc rdi
    0x44, 0x29, 0xd8, // sub eax, r11d
    0x44, 0x29, 0xe8, // sub eax, r13d
    0x49, 0xc1, 0xe3, 0x20, // shl r11, 0x20
    0x4c, 0x09, 0xd8, // or rax, r11
    0x41, 0xba, 0x05, 0x01, 0x00, 0x00, // mov r10d, 0x105
    0x45, 0x85, 0xed, // test r13d, r13d
    0x74, 0x37, // je 0x174 <store>
    0x41, 0x81, 0xc2, 0x00, 0x01, 0x00, 0x00, // add r10d, 0x100
    0xeb, 0x2e, // jmp 0x174 <store>
    0x31, 0xc0, // xor eax, eax
    0x81, 0x3f, 0x74, 0x72, 0x75, 0x65, // cmp dword ptr [rdi], 0x65757274
    0x75, 0x0c, // jne 0x15c <falseval>
    0x48, 0x83, 0xc7, 0x04, // add rdi, 0x4
    0x41, 0xba, 0x01, 0x01, 0x00, 0x00, // mov r10d, 0x101
    0xeb, 0x18, // jmp 0x174 <store>
    0x81, 0x3f, 0x66, 0x61, 0x6c, 0x73, // cmp dword ptr [rdi], 0x736c6166
    0x75, 0x27, // jne 0x18b <fail>
    0x80, 0x7f, 0x04, 0x65, // cmp byte ptr [rdi + 0x4], 0x65
    0x75, 0x21, // jne 0x18b <fail>
    0x48, 0x83, 0xc7, 0x05, // add rdi, 0x5
    0x41, 0xba, 0x01, 0x00, 0x00, 0x00, // mov r10d, 0x1
    0x41, 0xff, 0xc6, // inc r14d
    0x44, 0x89, 0x52, 0x10, // mov dword ptr [rdx + 0x10], r10d
    0x44, 0x89, 0x72, 0x14, // mov dword ptr [rdx + 0x14], r14d
    0x48, 0x89, 0x42, 0x18, // mov qword ptr [rdx + 0x18], rax
    0x41, 0xff, 0xc6, // inc r14d
    0x48, 0x83, 0xc2, 0x20, // add rdx, 0x20
    0xc3, // ret
    0x31, 0xff, // xor edi, edi
    0xc3, // ret
    0x66, 0x81, 0x3f, 0x2c, 0x0a, // cmp word ptr [rdi], 0xa2c
    0x75, 0xf6, // jne 0x18b <fail>
    0xc5, 0xfa, 0x6f, 0x47, 0x02, // vmovdqu xmm0, xmmword ptr [rdi + 0x2]
    0xc5, 0xf9, 0x74, 0xc5, // vpcmpeqb xmm0, xmm0, xmm5
    0xc5, 0xf9, 0xd7, 0xc0, // vpmovmskb eax, xmm0
    0xf7, 0xd0, // not eax
    0x0f, 0xbc, 0xc0, // bsf eax, eax
    0x48, 0x8d, 0x7c, 0x07, 0x02, // lea rdi, [rdi + rax + 0x2]
    0xc3, // ret
  };
  // clang-format on
  static constexpr U pos_scalar = 0;
  static constexpr U pos_integer = 27;
  static constexpr U pos_string = 141;
  static constexpr U pos_boolean = 326;
  static constexpr U pos_spacing = 398;

  [[gnu::noinline]] void compile(DomJitBudget& budget, const Node* nodes,
                                 U first, U prior, U count, const char* base,
                                 const char* end) {
    // Direct use of the internal plan must respect the same feature gate
    // as the indexed reader. Earlier x86-64 CPUs keep their normal parser.
    if (!::hosq::detail::cpu_supports_avx2()) {
      finished_ = true;
      return;
    }
    using enum DomRowJitX86::Reg;
    std::array<Byte, DomCodePage<DomObjectJit>::capacity> image;
    Emitter e{.bytes = image.data(), .data = data_.data(), .next = 2};
    data_[0] = data_[1] = 0x2020202020202020ULL;
    e.emit({0xf3, 0x0f, 0x1e, 0xfa});  // endbr64
    e.emit(
        {0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56});  // save nonvolatiles
    e.emit({0x48, 0x8b, 0x5c, 0x24, 0x30});  // rbx = marks, argument 7
    e.rr(0x89, r14, cx);
    e.rr(0x31, r12, r12);
    e.emit({0xe9});
    const auto start_run = e.relative();
    const auto miss = e.size;
    e.rr(0x89, ax, r12, true);
    e.literal(dx, 16);  // ignored if cursor is null
    const auto leave = e.size;
    e.emit(
        {0xc5, 0xf8, 0x77});  // vzeroupper on success, partial result and miss
    e.emit({0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b, 0xc3});
    const auto body = e.append(decoder);
    e.patch(start_run, e.size);
    bool spaces_loaded = false;
    auto call = [&](U target) {
      e.emit({0xe8});
      e.patch(e.relative(), body + target);
      e.rr(0x85, di, di, true);
      e.guard(0x84);
    };
    U built = 0;
    for (; built < count && built < max_fields; ++built) {
      const auto& key = nodes[first + 2 * built];
      const auto& val = nodes[first + 2 * built + 1];
      if (key.kind != DomKind::String || key.aux != hint ||
          key.count > max_wire - 3 || key.offset() == 0 ||
          key.offset() >= static_cast<std::size_t>(end - base))
        break;
      const char* begin = base + key.offset() - 1;
      if (end - begin < key.count + 3 || *begin != '"' ||
          begin[key.count + 1] != '"' || begin[key.count + 2] != ':')
        break;
      const char* value = begin + key.count + 3;
      while (value < end && value - begin < max_wire && space(*value)) ++value;
      if (value == end || space(*value)) break;
      const char* start = begin;
      if (built) {
        while (start > base && value - start < max_wire && space(start[-1]))
          --start;
        if (start == base || *--start != ',') break;
      }
      bool split =
          built && begin - start >= 2 && start[1] == '\n' && begin - start <= 18;
      if (split) {
        for (auto p = start + 2; p != begin; ++p) split &= *p == ' ';
        if (split) start = begin;
      }
      const auto width = static_cast<U>(value - start);
      if (width > max_wire) break;
      if (val.kind != DomKind::Bool && val.kind != DomKind::Null &&
          val.kind != DomKind::String && val.kind != DomKind::Int64)
        break;
      // At most 4 chunks of 16 bytes, plus the key/value stores,
      // cursor checks, optional separator and final return.
      if (data_.size() - e.next < words_per_key || image.size() - e.size < 224)
        break;
      if (!built) {
        if (end - start < 8) return;
        std::memcpy(&first_, start, 8);
        mask_ = ~std::uint64_t{} >> (8 * (8 - std::min(width, 8u)));
        first_ &= mask_;
      }
      if (built == 16) e.rr(0x89, r12, di, true);
      e.rr(0x39, di, si, true);  // cmp rdi,rsi
      e.guard(0x87);
      if (split) {
        if (!spaces_loaded) {
          e.emit({0xc4, 0xc1, 0x79, 0x6f, 0x29});  // vmovdqa xmm5,[r9]
          spaces_loaded = true;
        }
        call(pos_spacing);
      }
      if (width >= 32) {
        for (U off = 0; off < width; off += 32) {
          const U pos = std::min(off, width - 32);
          std::memcpy(data_.data() + e.next, start + pos, 32);
          e.emit({0xc5, 0xfe, 0x6f, 0x47, static_cast<Byte>(pos)});  // vmovdqu
          e.emit(
              {0xc4, 0xc1, 0x7d, 0x74, 0x81});  // vpcmpeqb ymm0,ymm0,[r9+disp32]
          e.immediate(U{8} * e.next);
          e.next += 4;
          e.emit({0xc5, 0xfd, 0xd7, 0xc0, 0x83, 0xf8,
                  0xff});  // vpmovmskb, cmp eax,-1
          e.guard(0x85);
        }
      } else if (width >= 16) {
        e.next += e.next & 1;
        for (U offset = 0; offset < width; offset += 16) {
          const auto pos = std::min(offset, width - 16);
          std::memcpy(data_.data() + e.next, start + pos, 16);
          e.emit({0xc5, 0xfa, 0x6f, 0x47, static_cast<Byte>(pos)});  // vmovdqu
          e.emit(
              {0xc4, 0xc1, 0x79, 0x74, 0x81});  // vpcmpeqb xmm0,xmm0,[r9+disp32]
          e.immediate(U{8} * e.next);
          e.next += 2;
          e.emit({0xc5, 0xf9, 0xd7, 0xc0, 0x66, 0x83, 0xf8,
                  0xff});  // vpmovmskb, cmp ax,-1
          e.guard(0x85);
        }
      } else {
        for (U off = 0; off < width; off += 8) {
          const U pos = width > 8 ? std::min(off, width - 8) : 0;
          const U n = std::min(width, 8u);
          std::uint64_t bytes{};
          std::memcpy(&bytes, start + pos, n);
          e.match(bytes, n, pos);
        }
      }
      e.key_store(dx, 0, key.count, text, static_cast<U>(begin - start + 1));
      e.emit({0x48, 0x83, 0xc7, static_cast<Byte>(width)});
      const bool same = val.kind == nodes[prior + 2 * built + 1].kind;
      call(same && val.kind == DomKind::String  ? pos_string
           : same && val.kind == DomKind::Int64 ? pos_integer
           : val.kind == DomKind::Bool          ? pos_boolean
                                                : pos_scalar);
      while (e.guard_count) e.patch(e.guards[--e.guard_count], miss);
    }
    if (built < (owner_ ? secondary_min : min_fields)) return;
    e.rr(0x89, ax, di, true);
    e.literal(dx, built);
    e.emit({0xe9});
    e.patch(e.relative(), leave);
    finished_ = true;
    if (owner_) {
      if (other_page_.publish(budget, image.data(), e.size))
        entry_ = other_page_.get();
    } else if (page_.publish(budget, image.data(), e.size))
      entry_ = page_.get();
    if (entry_) size_ = built;
  }
#else
  // All accepted values share one store and cursor advance. x8 points
  // at the fully validated stop bitmap. The integer path bounds the
  // digit count before accumulation. Escapes outside the supported
  // subset and out-of-range integers use the regular decoder.
  static_assert(text == 261 && ::hosq::detail::kDomDeferredString == 2);
  static constexpr std::array<U, 177> dispatch{
      0xb9400009u,  // ldr w9, [x0]
      0x528eadcau,  // mov w10, #0x756e            // =30062
      0x72ad8d8au,  // movk w10, #0x6c6c, lsl #16
      0x6b0a013fu,  // cmp w9, w10
      0x540000a1u,  // b.ne 0x24 <other>
      0x5280000bu,  // mov w11, #0x0               // =0
      0xd280000eu,  // mov x14, #0x0               // =0
      0x91001000u,  // add x0, x0, #0x4
      0x140000a2u,  // b 0x2a8 <store>
      0x12001d29u,  // and w9, w9, #0xff
      0x7100893fu,  // cmp w9, #0x22
      0x54000aa0u,  // b.eq 0x180 <string>
      0x3940000au,  // ldrb w10, [x0]
      0x7100b55fu,  // cmp w10, #0x2d
      0x1a9f17efu,  // cset w15, eq
      0x8b0f0000u,  // add x0, x0, x15
      0x3940000au,  // ldrb w10, [x0]
      0x7100c15fu,  // cmp w10, #0x30
      0x540000a1u,  // b.ne 0x5c <digits>
      0x3500138fu,  // cbnz w15, 0x2bc <fail>
      0xd280000eu,  // mov x14, #0x0               // =0
      0x91000400u,  // add x0, x0, #0x1
      0x14000048u,  // b 0x178 <numberdone>
      0xf9400009u,  // ldr x9, [x0]
      0xb204c7eau,  // mov x10, #0x3030303030303030 // =3472328296227680304
      0xcb0a012au,  // sub x10, x9, x10
      0xf94004abu,  // ldr x11, [x5, #0x8]
      0x8b0b012bu,  // add x11, x9, x11
      0xaa0b014au,  // orr x10, x10, x11
      0x9201c14au,  // and x10, x10, #0x8080808080808080
      0xb40002aau,  // cbz x10, 0xcc <longnum>
      0xdac0014au,  // rbit x10, x10
      0xdac0114au,  // clz x10, x10
      0x121d0d4au,  // and w10, w10, #0x78
      0x340011aau,  // cbz w10, 0x2bc <fail>
      0x8b4a0c00u,  // add x0, x0, x10, lsr #3
      0x4b0a03eau,  // neg w10, w10
      0x9200cd29u,  // and x9, x9, #0xf0f0f0f0f0f0f0f
      0x9aca2129u,  // lsl x9, x9, x10
      0x5280014bu,  // mov w11, #0xa               // =10
      0xd348fd2cu,  // lsr x12, x9, #8
      0x9b0b3129u,  // madd x9, x9, x11, x12
      0x92009d29u,  // and x9, x9, #0xff00ff00ff00ff
      0x52800c8bu,  // mov w11, #0x64              // =100
      0xd350fd2cu,  // lsr x12, x9, #16
      0x9b0b3129u,  // madd x9, x9, x11, x12
      0x92003d29u,  // and x9, x9, #0xffff0000ffff
      0x5284e20bu,  // mov w11, #0x2710            // =10000
      0xd360fd2cu,  // lsr x12, x9, #32
      0x1b0b312eu,  // madd w14, w9, w11, w12
      0x1400002au,  // b 0x170 <sign>
      0xd280000eu,  // mov x14, #0x0               // =0
      0x5280000du,  // mov w13, #0x0               // =0
      0x9200cd29u,  // and x9, x9, #0xf0f0f0f0f0f0f0f
      0x5280014bu,  // mov w11, #0xa               // =10
      0xd348fd2cu,  // lsr x12, x9, #8
      0x9b0b3129u,  // madd x9, x9, x11, x12
      0x92009d29u,  // and x9, x9, #0xff00ff00ff00ff
      0x52800c8bu,  // mov w11, #0x64              // =100
      0xd350fd2cu,  // lsr x12, x9, #16
      0x9b0b3129u,  // madd x9, x9, x11, x12
      0x92003d29u,  // and x9, x9, #0xffff0000ffff
      0x5284e20bu,  // mov w11, #0x2710            // =10000
      0xd360fd2cu,  // lsr x12, x9, #32
      0x1b0b3129u,  // madd w9, w9, w11, w12
      0x529c200au,  // mov w10, #0xe100            // =57600
      0x72a0beaau,  // movk w10, #0x5f5, lsl #16
      0x9b0a25ceu,  // madd x14, x14, x10, x9
      0x91002000u,  // add x0, x0, #0x8
      0x110021adu,  // add w13, w13, #0x8
      0x710041bfu,  // cmp w13, #0x10
      0x54000120u,  // b.eq 0x140 <tail>
      0xf9400009u,  // ldr x9, [x0]
      0xb204c7eau,  // mov x10, #0x3030303030303030 // =3472328296227680304
      0xcb0a012au,  // sub x10, x9, x10
      0xf94004abu,  // ldr x11, [x5, #0x8]
      0x8b0b012bu,  // add x11, x9, x11
      0xaa0b014au,  // orr x10, x10, x11
      0xf201c15fu,  // tst x10, #0x8080808080808080
      0x54fffcc0u,  // b.eq 0xd4 <chunk>
      0xd280014bu,  // mov x11, #0xa               // =10
      0x39400009u,  // ldrb w9, [x0]
      0x5100c129u,  // sub w9, w9, #0x30
      0x7100253fu,  // cmp w9, #0x9
      0x540000e8u,  // b.hi 0x16c <range>
      0x71004dbfu,  // cmp w13, #0x13
      0x54000b22u,  // b.hs 0x2bc <fail>
      0x9b0b25ceu,  // madd x14, x14, x11, x9
      0x91000400u,  // add x0, x0, #0x1
      0x110005adu,  // add w13, w13, #0x1
      0x17fffff7u,  // b 0x144 <nextdigit>
      0xb7f80a8eu,  // tbnz x14, #0x3f, 0x2bc <fail>
      0x710001ffu,  // cmp w15, #0x0
      0xda8e05ceu,  // cneg x14, x14, ne
      0x5280004bu,  // mov w11, #0x2               // =2
      0x1400004bu,  // b 0x2a8 <store>
      0x38401409u,  // ldrb w9, [x0], #0x1
      0x7100893fu,  // cmp w9, #0x22
      0x540009a1u,  // b.ne 0x2bc <fail>
      0xcb04000du,  // sub x13, x0, x4
      0x5280000fu,  // mov w15, #0x0               // =0
      0xaa0d03ecu,  // mov x12, x13
      0xd343fd8au,  // lsr x10, x12, #3
      0xf86a6909u,  // ldr x9, [x8, x10]
      0x9240098au,  // and x10, x12, #0x7
      0x9aca2529u,  // lsr x9, x9, x10
      0xb50000c9u,  // cbnz x9, 0x1c0 <hit>
      0x9100e58cu,  // add x12, x12, #0x39
      0x8b0c008bu,  // add x11, x4, x12
      0xeb01017fu,  // cmp x11, x1
      0x54ffff09u,  // b.ls 0x198 <scan>
      0x14000040u,  // b 0x2bc <fail>
      0xdac00129u,  // rbit x9, x9
      0xdac01129u,  // clz x9, x9
      0x8b09018cu,  // add x12, x12, x9
      0x8b0c0080u,  // add x0, x4, x12
      0x3840140au,  // ldrb w10, [x0], #0x1
      0x7100895fu,  // cmp w10, #0x22
      0x54000320u,  // b.eq 0x23c <finishstr>
      0x7101715fu,  // cmp w10, #0x5c
      0x540006e1u,  // b.ne 0x2bc <fail>
      0xeb01001fu,  // cmp x0, x1
      0x540006a8u,  // b.hi 0x2bc <fail>
      0x3940000au,  // ldrb w10, [x0]
      0x7100895fu,  // cmp w10, #0x22
      0x540001e0u,  // b.eq 0x230 <esc>
      0x7101715fu,  // cmp w10, #0x5c
      0x540001a0u,  // b.eq 0x230 <esc>
      0x7100bd5fu,  // cmp w10, #0x2f
      0x54000160u,  // b.eq 0x230 <esc>
      0x7101895fu,  // cmp w10, #0x62
      0x54000120u,  // b.eq 0x230 <esc>
      0x7101995fu,  // cmp w10, #0x66
      0x540000e0u,  // b.eq 0x230 <esc>
      0x7101b95fu,  // cmp w10, #0x6e
      0x540000a0u,  // b.eq 0x230 <esc>
      0x7101c95fu,  // cmp w10, #0x72
      0x54000060u,  // b.eq 0x230 <esc>
      0x7101d15fu,  // cmp w10, #0x74
      0x54000481u,  // b.ne 0x2bc <fail>
      0x9100098cu,  // add x12, x12, #0x2
      0x110005efu,  // add w15, w15, #0x1
      0x17ffffdeu,  // b 0x1b0 <check>
      0x4b0d018eu,  // sub w14, w12, w13
      0x4b0f01ceu,  // sub w14, w14, w15
      0xaa0d81ceu,  // orr x14, x14, x13, lsl #32
      0x528020abu,  // mov w11, #0x105             // =261
      0x710001ffu,  // cmp w15, #0x0
      0x1a9f07eau,  // cset w10, ne
      0x0b0a216bu,  // add w11, w11, w10, lsl #8
      0x14000014u,  // b 0x2a8 <store>
      0xb9400009u,  // ldr w9, [x0]
      0x528e4e8au,  // mov w10, #0x7274            // =29300
      0x72acaeaau,  // movk w10, #0x6575, lsl #16
      0x6b0a013fu,  // cmp w9, w10
      0x540000a1u,  // b.ne 0x280 <falseval>
      0x5280202bu,  // mov w11, #0x101             // =257
      0x91001000u,  // add x0, x0, #0x4
      0xd280000eu,  // mov x14, #0x0               // =0
      0x1400000bu,  // b 0x2a8 <store>
      0x528c2ccau,  // mov w10, #0x6166            // =24934
      0x72ae6d8au,  // movk w10, #0x736c, lsl #16
      0x6b0a013fu,  // cmp w9, w10
      0x54000181u,  // b.ne 0x2bc <fail>
      0x39401009u,  // ldrb w9, [x0, #0x4]
      0x7101953fu,  // cmp w9, #0x65
      0x54000121u,  // b.ne 0x2bc <fail>
      0x5280002bu,  // mov w11, #0x1               // =1
      0x91001400u,  // add x0, x0, #0x5
      0xd280000eu,  // mov x14, #0x0               // =0
      0x110004c6u,  // add w6, w6, #0x1
      0x2902184bu,  // stp w11, w6, [x2, #0x10]
      0xf9000c4eu,  // str x14, [x2, #0x18]
      0x91008042u,  // add x2, x2, #0x20
      0xd65f03c0u,  // ret
      0xd2800000u,  // mov x0, #0x0                // =0
      0xd65f03c0u,  // ret
  };
  static constexpr std::array<U, 14> separator{
      0x79400009u,  // ldrh w9, [x0]
      0x7128b13fu,  // cmp w9, #0xa2c
      0x54000141u,  // b.ne 0x30 <failure>
      0x3cc02000u,  // ldur q0, [x0, #0x2]
      0x6e238c00u,  // cmeq v0.16b, v0.16b, v3.16b
      0x0f0c8400u,  // shrn v0.8b, v0.8h, #0x4
      0x9e660009u,  // fmov x9, d0
      0x8a100129u,  // and x9, x9, x16
      0xeb10013fu,  // cmp x9, x16
      0x54000061u,  // b.ne 0x30 <failure>
      0x8b110000u,  // add x0, x0, x17
      0xd65f03c0u,  // ret
      0xd2800000u,  // mov x0, #0x0                // =0
      0xd65f03c0u,  // ret
  };
  static constexpr std::array<U, 5> indent_init{
      0x4f01e403u,  // movi v3.16b, #0x20
      0xdac01211u,  // clz x17, x16
      0xd342fe31u,  // lsr x17, x17, #2
      0xd2800249u,  // mov x9, #0x12               // =18
      0xcb110131u,  // sub x17, x9, x17
  };

  [[gnu::noinline]] void compile(DomJitBudget& budget, const Node* nodes,
                                 U first, U prior, U count, const char* base,
                                 const char* end) {
    std::array<U, DomCodePage<DomObjectJit, true>::capacity / sizeof(U)> words;
    std::copy(DomRowJit::fixed.begin(), DomRowJit::fixed.end(), data_.begin());
    Emitter e{.words = words.data(), .data = data_.data()};
    e.emit(0xd503245fu);  // bti c
    e.emit(0xaa0703f0u);  // mov x16,x7 (indent mask)
    e.emit(0xaa1e03e7u);  // mov x7,x30
    const auto entry = e.size;
    e.emit(0);
    auto miss = e.size;
    e.miss(false);
    const auto partial = e.size;
    e.emit(0x9e660080u);  // fmov x0,d4
    e.emit(0x52800201u);  // mov w1,#16
    e.emit(0xd65f00e0u);  // ret x7
    U spacing = 0;
    const auto scalar = e.append(dispatch);
    const auto signed_number = scalar + 12;
    const auto str = scalar + 96;
    const auto flag = scalar + 151;
    words[entry] = 0x14000000u | (e.size - entry);
    e.emit(0xaa0603e8u);  // mov x8,x6 (validated stop bitmap)

    U built = 0;
    // Each field has at most two key guards, one separator, one cursor
    // guard and one scalar guard. Patch them before starting another.
    for (; built < count && built < max_fields; ++built) {
      const auto& key = nodes[first + 2 * built];
      const auto& val = nodes[first + 2 * built + 1];
      if (key.kind != DomKind::String || key.aux != hint ||
          key.count > max_wire - 3 || key.offset() == 0 ||
          key.offset() >= static_cast<std::size_t>(end - base))
        break;
      const char* begin = base + key.offset() - 1;
      if (end - begin < key.count + 3 || *begin != '"' ||
          begin[key.count + 1] != '"' || begin[key.count + 2] != ':')
        break;
      const char* value = begin + key.count + 3;
      while (value < end && value - begin < max_wire && space(*value)) ++value;
      if (value == end || space(*value)) break;
      const char* start = begin;
      if (built) {
        while (start > base && value - start < max_wire && space(start[-1]))
          --start;
        if (start == base || *--start != ',') break;
      }
      bool split =
          built && begin - start >= 2 && start[1] == '\n' && begin - start <= 18;
      if (split) {
        for (auto p = start + 2; p != begin; ++p) split &= *p == ' ';
        if (split) start = begin;
      }
      const auto width = static_cast<U>(value - start);
      if (width > max_wire) break;
      if (val.kind != DomKind::Bool && val.kind != DomKind::Null &&
          val.kind != DomKind::String && val.kind != DomKind::Int64)
        break;
      // At most 1 checkpoint + 2 bounds + 2 spacing + 18 vector match
      // + 7 key stores + 1 advance + 3 scalar + 3 value + 1 advance.
      // Reserve two more words for the final length and return.
      const bool first_split = split && !spacing;
      const auto extra =
          first_split ? separator.size() + indent_init.size() + 1 : 0;
      if (data_.size() - e.next < words_per_key ||
          words.size() - e.size < 40 + extra)
        break;
      if (first_split) {
        // Only emit the indentation helper when a field actually needs it.
        e.emit(0x14000000u | (1 + separator.size()));
        spacing = e.append(separator);
        e.append(indent_init);
      }
      if (built == 16) {
        e.emit(0x9e670004u);  // fmov d4,x0 (cursor after 16 verified pairs)
        miss = partial;
      }
      if (!built) {
        if (end - start < 8) return;
        std::memcpy(&first_, start, 8);
        mask_ = ~std::uint64_t{} >> (8 * (8 - std::min(width, 8u)));
        first_ &= mask_;
      }
      e.emit(0xeb01001fu);  // cmp x0,x1
      e.guard(0x54000008u);
      if (split) {
        e.emit(0x94000000u | ((spacing - e.size) & 0x3ffffffu));
        e.guard(0xb4000000u);
      }
      if (width >= 16) {
        e.next += e.next & 1u;
        for (U offset = 0; offset < width; offset += 16) {
          const auto pos = std::min(offset, width - 16);
          std::memcpy(data_.data() + e.next, start + pos, 16);
          e.emit(0x3cc00000u | (pos << 12));           // ldur q0,[x0,#pos]
          e.emit(0x3dc000a1u | ((e.next / 2) << 10));  // ldr q1,[x5,#literal]
          e.next += 2;
          if (offset == 0) {
            e.emit(0x6e211c02u);  // eor v2.16b,v0.16b,v1.16b
          } else {
            e.emit(0x6e211c00u);  // eor v0.16b,v0.16b,v1.16b
            e.emit(0x4ea01c42u);  // orr v2.16b,v2.16b,v0.16b
          }
        }
        e.emit(0x6e30a842u);   // umaxv b2,v2.16b
        e.emit(0x1e260049u);   // fmov w9,s2
        e.guard(0x35000009u);  // cbnz w9,miss
      } else {
        for (U offset = 0; offset < width; offset += 8) {
          const auto pos = width >= 8 ? std::min(offset, width - 8) : 0u;
          const auto n = std::min(width, 8u);
          std::uint64_t bytes{};
          std::memcpy(&bytes, start + pos, n);
          e.match(bytes, n, pos);
        }
      }
      e.key_store(0, key.count, text, static_cast<U>(begin - start + 1), built,
                  false);
      e.emit(0x91000000u | (width << 10));  // add x0,x0,#width
      const bool same = val.kind == nodes[prior + 2 * built + 1].kind;
      const bool simple_string = same && val.kind == DomKind::String;
      const auto target = simple_string                        ? str
                          : same && val.kind == DomKind::Int64 ? signed_number
                          : val.kind == DomKind::Bool          ? flag
                                                               : scalar;
      e.emit(0x94000000u | ((target - e.size) & 0x3ffffffu));  // bl scalar
      e.guard(0xb4000000u);                                    // cbz x0,miss
      while (e.guard_count) {
        const U at = e.guards[--e.guard_count];
        words[at] |= ((miss - at) & 0x7ffffu) << 5;
      }
    }
    if (built < (owner_ ? secondary_min : min_fields)) return;
    e.emit(0x52800001u | (built << 5));  // mov w1,#built
    e.emit(0xd65f00e0u);                 // ret x7
    finished_ = true;
    if (owner_)
      entry_ = owner_->page_.second(budget, words.data(), sizeof(U) * e.size);
    else if (page_.publish(budget, words.data(), sizeof(U) * e.size))
      entry_ = page_.get();
    if (entry_) {
      size_ = built;
      has_split_ = spacing != 0;
    }
  }

#endif
 public:
  static constexpr U primary_min = 16;
  static constexpr U secondary_min = 8;

  auto can_extend() const noexcept -> bool {
#if defined(__x86_64__)
    return true;
#else
    return page_.has_second();
#endif
  }

  void attach(DomObjectJit& primary) { owner_ = &primary; }

  auto done() const -> bool { return finished_; }

  auto width() const -> U { return size_; }

  auto skip() const -> U { return skip_; }

// Consider the longest contiguous scalar run, including interior runs.
// A child container can occupy many nodes. Use its sibling link.
#if defined(__clang__) && __has_attribute(preserve_most)
  [[clang::preserve_most]]
#endif
  [[gnu::noinline]] void observe(DomJitBudget& budget, const Node* nodes, U root,
                                 U count, const char* base, const char* end) {
    if (count > 128 || !budget.attempts || end - base < 65536) return;
    // A stream of repeated or ineligible objects must not keep discovery
    // alive forever. Count scan work separately from candidate samples.
    // After seeing the primary run, sample equal-width objects at
    // powers of two. A width change is always examined immediately.
    if (++visits_ >= (owner_ ? 128u : 32u)) finished_ = true;
    if (count == repeated_width_ && !std::has_single_bit(visits_)) return;
    repeated_width_ = 0;
    U run_skip = 0;
    U pos = root + 1, first = pos, current = pos, start = 0, best = 0;
    for (U i = 0; i <= count; ++i) {
      const auto* v = i < count ? &nodes[pos + 1] : nullptr;
      if (!v || v->kind == DomKind::Object || v->kind == DomKind::Array) {
        if (i - start > best) {
          best = i - start;
          run_skip = start;
          first = current;
        }
        if (v) {
          start = i + 1;
          current = v->next_sibling;
        }
      }
      if (v) pos = v->next_sibling;
    }
    if (owner_ && owner_->skip() == run_skip) {
      repeated_width_ = count;
      return;
    }
    const U minimum = owner_ ? secondary_min : primary_min;
    if (best < minimum) return;
    if (++attempts_ >= 6) finished_ = true;
    // Save a node index, not an address into the relocatable node slab.
    // Allow a null observation paired with an integer or string.
    // Only compare already committed scalar siblings. The emitted code
    // independently verifies all keys, values and delimiters.
    const auto prior = previous_skip_ == run_skip ? previous_ : 0u;
    previous_skip_ = run_skip;
    previous_ = first;
    const auto limit = std::min({previous_count_, best, max_fields});
    previous_count_ = best;
    if (!prior) return;
    U i = 0;
    for (; i < limit; ++i) {
      const auto a = prior + 2 * i, b = first + 2 * i;
      const auto left = nodes[a + 1].kind, right = nodes[b + 1].kind;
      if (left != right) {
        const auto other = left == DomKind::Null ? right : left;
        if (left != DomKind::Null && right != DomKind::Null) break;
        if (other != DomKind::Int64 && other != DomKind::String) break;
      }
      const auto& x = nodes[a];
      const auto& y = nodes[b];
      if (x.aux != hint || y.aux != hint || x.count != y.count ||
          x.count > max_wire - 3 ||
          std::memcmp(base + x.offset(), base + y.offset(), x.count) != 0)
        break;
    }
    if (i < minimum) return;
    compile(budget, nodes, first, prior, i, base, end);
    if (size_) skip_ = run_skip;
  }

  struct Hit {
    char* cur;
    U matched;
  };
#if defined(__clang__)
  __attribute__((no_sanitize("function")))
#endif
#if defined(__clang__) && __has_attribute(preserve_most)
  [[clang::preserve_most]]
#endif
  [[gnu::noinline]] auto consume(char* cur, const char* end, const char* base,
                                 const std::uint64_t* marks, Node* nodes,
                                 U available, U index, [[maybe_unused]] U count)
      -> Hit {
    if (available < 2 * size_ || end - cur < tail) return {cur, 0};
    std::uint64_t word;
    std::memcpy(&word, cur, 8);
    if ((word & mask_) != first_) return {cur, 0};
    if (pause_) {
      --pause_;
      return {cur, 0};
    }
    unsigned indent = 0;
    if (has_split_)
      while (indent < 16 && cur - base > indent &&
             cur[-1 - static_cast<int>(indent)] == ' ')
        ++indent;
    const std::uint64_t spaces =
        indent ? ~std::uint64_t{} >> (64 - 4 * indent) : 0;
    const auto result = reinterpret_cast<Kernel>(entry_)(
        cur, end - tail, nodes, index + 1, base, data_.data(), marks, spaces);
    auto* after = result.after;
    if (!after || after >= end ||
        (*after != ',' && *after != '}' && !space(*after))) {
      if (++misses_ >= 8)
        size_ = 0;
      else if (misses_ >= 2)
        pause_ = 1u << misses_;
      return {cur, 0};
    }
    misses_ = 0;
    return {after, static_cast<U>(result.fields)};
  }
};

struct ObjectPlans : DomObjectJit {
  DomObjectJit other;

  ObjectPlans() { other.attach(*this); }
};

}  // namespace hosq::json::detail
#endif
