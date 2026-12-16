#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::json::detail {

struct DomRowJitX86 {
  using Byte = std::uint8_t;
  using U = std::uint32_t;

  // SysV x86-64 entry ABI. The internal scalar routines advance RDI and return
  // node attributes in R10D and payload in RAX. They can clobber RCX, R11,
  // R12, XMM0, XMM1 and XMM6. RBX and R12-R15 are saved by the outer entry.
  enum class Reg : Byte { ax, cx, dx, bx, sp, bp, si, di, r8, r9, r10, r11, r12, r13, r14, r15 };
  using enum Reg;

  struct Emitter {
    Byte* bytes{};
    std::uint64_t* data{};
    unsigned next = constants.size();
    unsigned size{};
    std::array<unsigned, 4 * 8 + 1> guards{};
    unsigned guard_count{};

    void emit(std::initializer_list<Byte> ops) noexcept {
      for (const auto op : ops) bytes[size++] = op;
    }

    template <class T>
    void immediate(T value) noexcept {
      std::memcpy(bytes + size, &value, sizeof(value));
      size += sizeof(value);
    }

    // Zero relative displacement until the target is known. Offsets are
    // measured from the end of the four-byte displacement.
    auto relative() noexcept -> unsigned {
      const auto offset = size;
      immediate(U{});
      return offset;
    }

    void patch(unsigned at, unsigned to) noexcept {
      const auto delta = static_cast<std::int32_t>(to) - static_cast<std::int32_t>(at + sizeof(U));
      std::memcpy(bytes + at, &delta, sizeof(delta));
    }

    void guard(Byte condition) noexcept {
      emit({0x0f, condition});
      guards[guard_count++] = relative();
    }

    static constexpr auto code(Reg reg) noexcept -> unsigned { return static_cast<unsigned>(reg); }

    void rex(bool wide, Reg reg, Reg index, Reg base) noexcept {
      const auto byte = static_cast<Byte>(0x40 | (wide ? 8 : 0) | ((code(reg) & 8) >> 1) |
                                          ((code(index) & 8) >> 2) | (code(base) >> 3));
      if (byte != 0x40) emit({byte});
    }

    static constexpr auto modrm(unsigned mode, Reg reg, Reg rm) noexcept -> Byte {
      return static_cast<Byte>((mode << 6) | ((code(reg) & 7) << 3) | (code(rm) & 7));
    }

    void rr(Byte op, Reg destination, Reg source, bool wide = false) noexcept {
      rex(wide, source, ax, destination);
      emit({op, modrm(3, source, destination)});
    }

    void mem(Byte op, Reg reg, Reg base, unsigned displacement, bool wide = false) noexcept {
      rex(wide, reg, ax, base);
      // Memory users never use RSP or R12 as a base (which need a SIB).
      if (displacement == 0 && (code(base) & 7) != code(bp)) {
        emit({op, modrm(0, reg, base)});
      } else if (displacement < 128) {
        emit({op, modrm(1, reg, base), static_cast<Byte>(displacement)});
      } else {
        emit({op, modrm(2, reg, base)});
        immediate(static_cast<U>(displacement));
      }
    }

    void lea(Reg reg, Reg base, Reg index, unsigned scale, bool wide = false) noexcept {
      rex(wide, reg, index, base);
      const auto sib = static_cast<Byte>((scale << 6) | ((code(index) & 7) << 3) | (code(base) & 7));
      // Explicit zero displacement also handles R13 as a base.
      emit({0x8d, modrm(1, reg, sp), sib, 0});
    }

    void literal(Reg reg, U value) noexcept {
      rex(false, ax, ax, reg);
      emit({static_cast<Byte>(0xb8 | (code(reg) & 7))});
      immediate(value);
    }

    void match(std::uint64_t wire, unsigned length, unsigned offset) noexcept {
      const bool wide = length != 4;
      mem(0x8b, ax, di, offset, wide);  // mov eax/rax,[rdi+offset]
      if (wide && length < 8) {
        const auto shift = static_cast<Byte>(8 * (8 - length));
        emit({0x48, 0xc1, 0xe0, shift});  // shl rax,shift
        wire <<= shift;
      }
      data[next] = wire;
      mem(0x3b, ax, r9, 8 * next++, wide);  // cmp eax/rax,[r9+disp]
      guard(0x85);                          // jne miss
    }

    void key_store(Reg nodes, unsigned offset, unsigned key_len, unsigned attr,
                   unsigned prefix_len) noexcept {
      rr(0x89, r11, di);                                        // mov r11d,edi
      rr(0x29, r11, r8);                                        // sub r11d,r8d
      emit({0x41, 0x83, 0xc3, static_cast<Byte>(prefix_len)});  // add r11d,prefix
      mem(0xc7, ax, nodes, offset);
      immediate(static_cast<U>(attr));
      mem(0x89, r14, nodes, offset + 4);
      mem(0xc7, ax, nodes, offset + 8);
      immediate(static_cast<U>(key_len));
      mem(0x89, r11, nodes, offset + 12);
    }

    void value_store(Reg nodes, unsigned offset, bool last, bool string_value,
                     unsigned string_attr) noexcept {
      if (last) {
        literal(r14, ~U{});
      } else {
        emit({0x41, 0xff, 0xc6});  // inc r14d
      }
      if (string_value) {
        mem(0xc7, ax, nodes, offset);
        immediate(static_cast<U>(string_attr));
      } else {
        mem(0x89, r10, nodes, offset);
      }
      mem(0x89, r14, nodes, offset + 4);
      mem(0x89, ax, nodes, offset + 8, true);
    }

    template <std::size_t N>
    auto append(const std::array<Byte, N>& fragment) noexcept -> unsigned {
      const auto offset = size;
      std::memcpy(bytes + size, fragment.data(), N);
      size += N;
      return offset;
    }
  };

  // R9 points to the binary64 divisor, integer digit bias and four SSE2
  // constants. For ASCII validation, adding 0x60 in byte lanes makes exactly
  // 0x20..0x7e land in the signed range -128..-34.
  static constexpr std::array constants{
      std::bit_cast<std::uint64_t>(1000000.0), std::uint64_t{0x4646464646464646},
      std::uint64_t{0x2222222222222222},       std::uint64_t{0x2222222222222222},
      std::uint64_t{0x5c5c5c5c5c5c5c5c},       std::uint64_t{0x5c5c5c5c5c5c5c5c},
      std::uint64_t{0x6060606060606060},       std::uint64_t{0x6060606060606060},
      std::uint64_t{0xdededededededede},       std::uint64_t{0xdededededededede},
  };

  // Position-independent machine-code fragments. Internal branch targets are
  // relative to the fragment's own start. The enclosing row checks separators.

  // Classify and reduce 1..7 positive digits in byte lanes.
  static constexpr std::array<Byte, 164> integer{
      0x4c, 0x8b, 0x17,                                            // mov r10, qword ptr [rdi]
      0x48, 0xb8, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30,  // movabs rax, 0x3030303030303030
      0x4c, 0x89, 0xd1,                                            // mov rcx, r10
      0x48, 0x29, 0xc1,                                            // sub rcx, rax
      0x4d, 0x89, 0xd3,                                            // mov r11, r10
      0x4d, 0x03, 0x59, 0x08,                                      // add r11, qword ptr [r9 + 0x8]
      0x4c, 0x09, 0xd9,                                            // or rcx, r11
      0x48, 0xb8, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,  // movabs rax, -0x7f7f7f7f7f7f7f80
      0x48, 0x21, 0xc1,                                            // and rcx, rax
      0x74, 0x75,                                                  // je +0xa1
      0x48, 0x0f, 0xbc, 0xc9,                                      // bsf rcx, rcx
      0x83, 0xe1, 0x78,                                            // and ecx, 0x78
      0x74, 0x6c,                                                  // je +0xa1
      0x83, 0xf9, 0x08,                                            // cmp ecx, 0x8
      0x74, 0x06,                                                  // je +0x40
      0x41, 0xf6, 0xc2, 0x0f,                                      // test r10b, 0xf
      0x74, 0x61,                                                  // je +0xa1
      0x41, 0x89, 0xcb,                                            // mov r11d, ecx
      0x41, 0xc1, 0xeb, 0x03,                                      // shr r11d, 0x3
      0x4c, 0x01, 0xdf,                                            // add rdi, r11
      0xf7, 0xd9,                                                  // neg ecx
      0x48, 0xb8, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f,  // movabs rax, 0xf0f0f0f0f0f0f0f
      0x49, 0x21, 0xc2,                                            // and r10, rax
      0x49, 0xd3, 0xe2,                                            // shl r10, cl
      0x4d, 0x89, 0xd3,                                            // mov r11, r10
      0x49, 0xc1, 0xeb, 0x08,                                      // shr r11, 0x8
      0x4d, 0x6b, 0xd2, 0x0a,                                      // imul r10, r10, 0xa
      0x4d, 0x01, 0xda,                                            // add r10, r11
      0x48, 0xb8, 0xff, 0x00, 0xff, 0x00, 0xff, 0x00, 0xff, 0x00,  // movabs rax, 0xff00ff00ff00ff
      0x49, 0x21, 0xc2,                                            // and r10, rax
      0x4d, 0x89, 0xd3,                                            // mov r11, r10
      0x49, 0xc1, 0xeb, 0x10,                                      // shr r11, 0x10
      0x4d, 0x6b, 0xd2, 0x64,                                      // imul r10, r10, 0x64
      0x4d, 0x01, 0xda,                                            // add r10, r11
      0x41, 0x0f, 0xb7, 0xc2,                                      // movzx eax, r10w
      0x49, 0xc1, 0xea, 0x20,                                      // shr r10, 0x20
      0x45, 0x0f, 0xb7, 0xd2,                                      // movzx r10d, r10w
      0x69, 0xc0, 0x10, 0x27, 0x00, 0x00,                          // imul eax, eax, 0x2710
      0x44, 0x01, 0xd0,                                            // add eax, r10d
      0x41, 0xba, 0x02, 0x00, 0x00, 0x00,                          // mov r10d, 0x2
      0xc3,                                                        // ret
      0x31, 0xff,                                                  // xor edi, edi
      0xc3,                                                        // ret
  };

  // Convert a bounded decimal to signed binary64 using exact millionths.
  static constexpr std::array<Byte, 295> decimal{
      0x45, 0x31, 0xe4,                          // xor r12d, r12d
      0x80, 0x3f, 0x2d,                          // cmp byte ptr [rdi], 0x2d
      0x41, 0x0f, 0x94, 0xc4,                    // sete r12b
      0x4c, 0x01, 0xe7,                          // add rdi, r12
      0x44, 0x0f, 0xb6, 0x1f,                    // movzx r11d, byte ptr [rdi]
      0x41, 0x83, 0xeb, 0x30,                    // sub r11d, 0x30
      0x41, 0x83, 0xfb, 0x09,                    // cmp r11d, 0x9
      0x0f, 0x87, 0x05, 0x01, 0x00, 0x00,        // ja +0x124
      0x48, 0xff, 0xc7,                          // inc rdi
      0x44, 0x0f, 0xb6, 0x17,                    // movzx r10d, byte ptr [rdi]
      0x48, 0xff, 0xc7,                          // inc rdi
      0x41, 0x83, 0xfa, 0x2e,                    // cmp r10d, 0x2e
      0x74, 0x4c,                                // je +0x7b
      0x45, 0x85, 0xdb,                          // test r11d, r11d
      0x0f, 0x84, 0xec, 0x00, 0x00, 0x00,        // je +0x124
      0x41, 0x83, 0xea, 0x30,                    // sub r10d, 0x30
      0x41, 0x83, 0xfa, 0x09,                    // cmp r10d, 0x9
      0x0f, 0x87, 0xde, 0x00, 0x00, 0x00,        // ja +0x124
      0x45, 0x6b, 0xdb, 0x0a,                    // imul r11d, r11d, 0xa
      0x45, 0x01, 0xd3,                          // add r11d, r10d
      0x44, 0x0f, 0xb6, 0x17,                    // movzx r10d, byte ptr [rdi]
      0x48, 0xff, 0xc7,                          // inc rdi
      0x41, 0x83, 0xfa, 0x2e,                    // cmp r10d, 0x2e
      0x74, 0x21,                                // je +0x7b
      0x41, 0x83, 0xea, 0x30,                    // sub r10d, 0x30
      0x41, 0x83, 0xfa, 0x09,                    // cmp r10d, 0x9
      0x0f, 0x87, 0xbc, 0x00, 0x00, 0x00,        // ja +0x124
      0x45, 0x6b, 0xdb, 0x0a,                    // imul r11d, r11d, 0xa
      0x45, 0x01, 0xd3,                          // add r11d, r10d
      0x80, 0x3f, 0x2e,                          // cmp byte ptr [rdi], 0x2e
      0x0f, 0x85, 0xac, 0x00, 0x00, 0x00,        // jne +0x124
      0x48, 0xff, 0xc7,                          // inc rdi
      0x8b, 0x07,                                // mov eax, dword ptr [rdi]
      0x44, 0x8d, 0x90, 0x46, 0x46, 0x46, 0x46,  // lea r10d, [rax + 0x46464646]
      0x8d, 0x88, 0xd0, 0xcf, 0xcf, 0xcf,        // lea ecx, [rax - 0x30303030]
      0x41, 0x09, 0xca,                          // or r10d, ecx
      0x41, 0xf7, 0xc2, 0x80, 0x80, 0x80, 0x80,  // test r10d, 0x80808080
      0x0f, 0x85, 0x8a, 0x00, 0x00, 0x00,        // jne +0x124
      0x25, 0x0f, 0x0f, 0x0f, 0x0f,              // and eax, 0xf0f0f0f
      0x89, 0xc1,                                // mov ecx, eax
      0xc1, 0xe9, 0x08,                          // shr ecx, 0x8
      0x8d, 0x04, 0x80,                          // lea eax, [rax + 4*rax]
      0x8d, 0x04, 0x41,                          // lea eax, [rcx + 2*rax]
      0x25, 0xff, 0x00, 0xff, 0x00,              // and eax, 0xff00ff
      0x89, 0xc1,                                // mov ecx, eax
      0xc1, 0xe9, 0x10,                          // shr ecx, 0x10
      0x6b, 0xc0, 0x64,                          // imul eax, eax, 0x64
      0x0f, 0xb7, 0xc0,                          // movzx eax, ax
      0x01, 0xc8,                                // add eax, ecx
      0x6b, 0xc0, 0x64,                          // imul eax, eax, 0x64
      0x48, 0x83, 0xc7, 0x04,                    // add rdi, 0x4
      0x44, 0x0f, 0xb6, 0x17,                    // movzx r10d, byte ptr [rdi]
      0x41, 0x83, 0xea, 0x30,                    // sub r10d, 0x30
      0x41, 0x83, 0xfa, 0x0a,                    // cmp r10d, 0xa
      0x73, 0x1f,                                // jae +0xf0
      0x47, 0x8d, 0x14, 0x92,                    // lea r10d, [r10 + 4*r10]
      0x42, 0x8d, 0x04, 0x50,                    // lea eax, [rax + 2*r10]
      0x48, 0xff, 0xc7,                          // inc rdi
      0x44, 0x0f, 0xb6, 0x17,                    // movzx r10d, byte ptr [rdi]
      0x41, 0x83, 0xea, 0x30,                    // sub r10d, 0x30
      0x41, 0x83, 0xfa, 0x0a,                    // cmp r10d, 0xa
      0x73, 0x06,                                // jae +0xf0
      0x44, 0x01, 0xd0,                          // add eax, r10d
      0x48, 0xff, 0xc7,                          // inc rdi
      0x45, 0x69, 0xdb, 0x40, 0x42, 0x0f, 0x00,  // imul r11d, r11d, 0xf4240
      0x44, 0x01, 0xd8,                          // add eax, r11d
      0x45, 0x31, 0xd2,                          // xor r10d, r10d
      0x3d, 0xe8, 0x03, 0x00, 0x00,              // cmp eax, 0x3e8
      0x41, 0x0f, 0x93, 0xc2,                    // setae r10b
      0x41, 0xc1, 0xe2, 0x08,                    // shl r10d, 0x8
      0x41, 0x83, 0xca, 0x04,                    // or r10d, 0x4
      0xf2, 0x0f, 0x2a, 0xc0,                    // cvtsi2sd xmm0, eax
      0xf2, 0x41, 0x0f, 0x5e, 0x01,              // divsd xmm0, qword ptr [r9]
      0x66, 0x48, 0x0f, 0x7e, 0xc0,              // movq rax, xmm0
      0x49, 0xc1, 0xe4, 0x3f,                    // shl r12, 0x3f
      0x4c, 0x09, 0xe0,                          // or rax, r12
      0xc3,                                      // ret
      0x31, 0xff,                                // xor edi, edi
      0xc3,                                      // ret
  };

  // Scan with SSE2 and validate any non-ASCII sequences before resuming.
  static constexpr std::array<Byte, 311> string{
      0x80, 0x3f, 0x22,                          // cmp byte ptr [rdi], 0x22
      0x0f, 0x85, 0x2b, 0x01, 0x00, 0x00,        // jne +0x134
      0x48, 0xff, 0xc7,                          // inc rdi
      0x49, 0x89, 0xfc,                          // mov r12, rdi
      0xf3, 0x0f, 0x6f, 0x07,                    // movdqu xmm0, xmmword ptr [rdi]
      0x66, 0x0f, 0x6f, 0xc8,                    // movdqa xmm1, xmm0
      0x66, 0x0f, 0xfc, 0xcc,                    // paddb xmm1, xmm4
      0x66, 0x0f, 0x64, 0xcd,                    // pcmpgtb xmm1, xmm5
      0x66, 0x0f, 0x6f, 0xf0,                    // movdqa xmm6, xmm0
      0x66, 0x0f, 0x74, 0xf2,                    // pcmpeqb xmm6, xmm2
      0x66, 0x0f, 0x74, 0xc3,                    // pcmpeqb xmm0, xmm3
      0x66, 0x0f, 0xeb, 0xce,                    // por xmm1, xmm6
      0x66, 0x0f, 0xeb, 0xc8,                    // por xmm1, xmm0
      0x66, 0x44, 0x0f, 0xd7, 0xd1,              // pmovmskb r10d, xmm1
      0x45, 0x85, 0xd2,                          // test r10d, r10d
      0x75, 0x0e,                                // jne +0x4b
      0x48, 0x83, 0xc7, 0x10,                    // add rdi, 0x10
      0x48, 0x39, 0xf7,                          // cmp rdi, rsi
      0x76, 0xc9,                                // jbe +0xf
      0xe9, 0xe9, 0x00, 0x00, 0x00,              // jmp +0x134
      0x45, 0x0f, 0xbc, 0xd2,                    // bsf r10d, r10d
      0x4c, 0x01, 0xd7,                          // add rdi, r10
      0x44, 0x0f, 0xb6, 0x17,                    // movzx r10d, byte ptr [rdi]
      0x48, 0xff, 0xc7,                          // inc rdi
      0x41, 0x83, 0xfa, 0x22,                    // cmp r10d, 0x22
      0x75, 0x12,                                // jne +0x71
      0x89, 0xf8,                                // mov eax, edi
      0x44, 0x29, 0xe0,                          // sub eax, r12d
      0xff, 0xc8,                                // dec eax
      0x45, 0x29, 0xc4,                          // sub r12d, r8d
      0x49, 0xc1, 0xe4, 0x20,                    // shl r12, 0x20
      0x4c, 0x09, 0xe0,                          // or rax, r12
      0xc3,                                      // ret
      0x41, 0x81, 0xfa, 0xc2, 0x00, 0x00, 0x00,  // cmp r10d, 0xc2
      0x0f, 0x82, 0xb6, 0x00, 0x00, 0x00,        // jb +0x134
      0x41, 0x81, 0xfa, 0xf4, 0x00, 0x00, 0x00,  // cmp r10d, 0xf4
      0x0f, 0x87, 0xa9, 0x00, 0x00, 0x00,        // ja +0x134
      0x44, 0x0f, 0xb6, 0x1f,                    // movzx r11d, byte ptr [rdi]
      0x44, 0x89, 0xd9,                          // mov ecx, r11d
      0x81, 0xe1, 0xc0, 0x00, 0x00, 0x00,        // and ecx, 0xc0
      0x81, 0xf9, 0x80, 0x00, 0x00, 0x00,        // cmp ecx, 0x80
      0x0f, 0x85, 0x90, 0x00, 0x00, 0x00,        // jne +0x134
      0x48, 0xff, 0xc7,                          // inc rdi
      0x41, 0x81, 0xfa, 0xe0, 0x00, 0x00, 0x00,  // cmp r10d, 0xe0
      0x72, 0x7b,                                // jb +0x12b
      0x0f, 0xb6, 0x0f,                          // movzx ecx, byte ptr [rdi]
      0x81, 0xe1, 0xc0, 0x00, 0x00, 0x00,        // and ecx, 0xc0
      0x81, 0xf9, 0x80, 0x00, 0x00, 0x00,        // cmp ecx, 0x80
      0x75, 0x73,                                // jne +0x134
      0x48, 0xff, 0xc7,                          // inc rdi
      0x41, 0x81, 0xfa, 0xf0, 0x00, 0x00, 0x00,  // cmp r10d, 0xf0
      0x73, 0x26,                                // jae +0xf3
      0x41, 0x81, 0xfa, 0xe0, 0x00, 0x00, 0x00,  // cmp r10d, 0xe0
      0x75, 0x09,                                // jne +0xdf
      0x41, 0x81, 0xfb, 0xa0, 0x00, 0x00, 0x00,  // cmp r11d, 0xa0
      0x72, 0x55,                                // jb +0x134
      0x41, 0x81, 0xfa, 0xed, 0x00, 0x00, 0x00,  // cmp r10d, 0xed
      0x75, 0x43,                                // jne +0x12b
      0x41, 0x81, 0xfb, 0xa0, 0x00, 0x00, 0x00,  // cmp r11d, 0xa0
      0x73, 0x43,                                // jae +0x134
      0xeb, 0x38,                                // jmp +0x12b
      0x0f, 0xb6, 0x0f,                          // movzx ecx, byte ptr [rdi]
      0x81, 0xe1, 0xc0, 0x00, 0x00, 0x00,        // and ecx, 0xc0
      0x81, 0xf9, 0x80, 0x00, 0x00, 0x00,        // cmp ecx, 0x80
      0x75, 0x30,                                // jne +0x134
      0x48, 0xff, 0xc7,                          // inc rdi
      0x41, 0x81, 0xfa, 0xf0, 0x00, 0x00, 0x00,  // cmp r10d, 0xf0
      0x75, 0x09,                                // jne +0x119
      0x41, 0x81, 0xfb, 0x90, 0x00, 0x00, 0x00,  // cmp r11d, 0x90
      0x72, 0x1b,                                // jb +0x134
      0x41, 0x81, 0xfa, 0xf4, 0x00, 0x00, 0x00,  // cmp r10d, 0xf4
      0x75, 0x09,                                // jne +0x12b
      0x41, 0x81, 0xfb, 0x90, 0x00, 0x00, 0x00,  // cmp r11d, 0x90
      0x73, 0x09,                                // jae +0x134
      0x48, 0x39, 0xf7,                          // cmp rdi, rsi
      0x0f, 0x86, 0xdb, 0xfe, 0xff, 0xff,        // jbe +0xf
      0x31, 0xff,                                // xor edi, edi
      0xc3,                                      // ret
  };

  template <class Member>
  static auto emit(void* page, std::uint64_t* data, const Member* members, unsigned count,
                   unsigned string_attr, bool permuted) noexcept -> unsigned {
    using Kind = decltype(members->kind);
    // A field emits at most two key checks, a bounds and a scalar guard,
    // an optional span lookup, and the stores for two adjacent DOM nodes.
    static_assert(64 + 8 * 160 + integer.size() + decimal.size() + string.size() <= 4096);
    Emitter e{.bytes = static_cast<Byte*>(page), .data = data};
    e.emit({0xf3, 0x0f, 0x1e, 0xfa});                                // endbr64
    e.emit({0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57});  // push rbx,r12-r15
    if (permuted) e.rr(0x89, bx, di, true);                          // mov rbx,rdi (spans)
    e.rr(0x89, permuted ? r13 : r14, cx);                            // first value index
    bool use_integer = false;
    bool use_decimal = false;
    bool use_string = false;
    for (unsigned i = 0; i < count; ++i) {
      const auto kind = members[i].kind;
      use_decimal |= kind == Kind::Double;
      use_string |= kind == Kind::String;
      use_integer |= kind == Kind::Int64 || kind == Kind::Uint64;
    }
    if (use_string) {
      e.emit({0xf3, 0x41, 0x0f, 0x6f, 0x51, 0x10});  // movdqu xmm2,[r9+16] (quote)
      e.emit({0xf3, 0x41, 0x0f, 0x6f, 0x59, 0x20});  // movdqu xmm3,[r9+32] (backslash)
      e.emit({0xf3, 0x41, 0x0f, 0x6f, 0x61, 0x30});  // movdqu xmm4,[r9+48] (range bias)
      e.emit({0xf3, 0x41, 0x0f, 0x6f, 0x69, 0x40});  // movdqu xmm5,[r9+64] (range limit)
    }
    std::array<unsigned, 8> calls{};
    for (unsigned i = 0; i < count; ++i) {
      const auto& member = members[i];
      const unsigned prepend = !permuted && i != 0;
      const auto length = member.length + prepend;
      const auto low = prepend ? (member.prefix << 8) | ',' : member.prefix;
      const auto high = prepend ? (member.suffix << 8) | (member.prefix >> 56) : member.suffix;
      if (permuted) e.mem(0x8b, di, bx, 24 * i, true);  // mov rdi,[rbx+24*i]
      e.rr(0x39, di, si, true);                         // cmp rdi,rsi
      e.guard(0x87);                                    // ja miss
      e.match(low, std::min(length, 8u), 0);
      if (length > 8) {
        const unsigned offset = length - 8;
        const auto tail = offset == 8 ? high : (low >> (8 * offset)) | (high << (8 * (8 - offset)));
        e.match(tail, 8, offset);
      }
      if (permuted) {
        e.mem(0x8b, cx, bx, 24 * i + 16);  // mov ecx,[rbx+24*i+16]
        e.lea(r14, r13, cx, 1);            // lea r14d,[r13+rcx*2]
        e.emit({0xc1, 0xe1, 5});           // shl ecx,5
        e.lea(r15, dx, cx, 0, true);       // lea r15,[rdx+rcx]
      }
      const auto dest = permuted ? r15 : dx;
      const auto offset = permuted ? 0u : 32 * i;
      e.key_store(dest, offset, member.key_len, string_attr, 1 + prepend);
      e.emit({0x48, 0x83, 0xc7, static_cast<Byte>(length)});  // add rdi,length
      e.emit({0xe8});                                         // call scalar fragment
      calls[i] = e.relative();
      if (permuted) {
        e.mem(0x3b, di, bx, 24 * i + 8, true);  // cmp rdi,[rbx+24*i+8]
      } else {
        e.rr(0x85, di, di, true);  // test rdi,rdi
      }
      e.guard(permuted ? 0x85 : 0x84);  // jne/je miss
      const bool last = !permuted && i + 1 == count;
      e.value_store(dest, offset + 16, last, member.kind == Kind::String, string_attr);
      if (!permuted && !last) e.emit({0x41, 0xff, 0xc6});  // inc r14d
    }
    if (!permuted) {
      e.emit({0x80, 0x3f, '}'});   // cmp byte ptr [rdi],'}'
      e.guard(0x85);               // jne miss
      e.emit({0x48, 0xff, 0xc7});  // inc rdi
    }
    e.rr(0x89, ax, di, true);  // mov rax,rdi
    e.emit({0xeb, 2});         // jmp epilogue
    for (unsigned i = 0; i < e.guard_count; ++i) e.patch(e.guards[i], e.size);
    e.emit({0x31, 0xc0});                                                  // xor eax,eax (miss)
    e.emit({0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5b, 0xc3});  // pop r15-r12,rbx; ret
    const auto integer_start = use_integer ? e.append(integer) : 0;
    const auto decimal_start = use_decimal ? e.append(decimal) : 0;
    const auto string_start = use_string ? e.append(string) : 0;
    for (unsigned i = 0; i < count; ++i) {
      const auto kind = members[i].kind;
      e.patch(calls[i], kind == Kind::String   ? string_start
                        : kind == Kind::Double ? decimal_start
                                               : integer_start);
    }
    return e.size;
  }
};

}  // namespace hosq::json::detail
