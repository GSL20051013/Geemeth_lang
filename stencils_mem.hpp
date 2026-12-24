#pragma once
#include <cstdint>

namespace Geemeth {

static const uint8_t S_LOAD_MEM[]    = { 0x48, 0x8B, 0x83, 0,0,0,0 };
static const uint8_t S_STORE_MEM[]   = { 0x48, 0x89, 0x83, 0,0,0,0 };
static const uint8_t S_ADD_MEM_I8[]  = { 0x48, 0x83, 0x83, 0,0,0,0, 0 };

// Struct / Bitfield / Array Stencils (RDX-indirect to avoid R12/RBP SIB issues)
static const uint8_t S_LEA_FRAME[]     = { 0x48, 0x8D, 0x83, 0,0,0,0 };
static const uint8_t S_LOAD_PTR_OFF[]  = { 0x48, 0x89, 0xC2, 0x48, 0x8B, 0x82, 0,0,0,0 };
static const uint8_t S_STORE_PTR_OFF[] = { 0x48, 0x89, 0xC2, 0x48, 0x89, 0x82, 0,0,0,0 };

static const uint8_t S_GET_BIT_CONST[] = {
    0x48, 0x89, 0xC2,                         // 0:  mov rdx, r_ptr
    0x48, 0x8B, 0x82, 0,0,0,0,                // 3:  mov rax, [rdx + word_off*8]
    0x48, 0xC1, 0xE8, 0,                      // 10: shr rax, bpos
    0x48, 0xBA, 0,0,0,0,0,0,0,0,              // 14: movabs rdx, mask64
    0x48, 0x21, 0xD0,                         // 24: and rax, rdx
    0x48, 0x89, 0xC0                          // 27: mov r_dst, rax
};

static const uint8_t S_SET_BIT_CONST[] = {
    0x48, 0x89, 0xC2,                         // 0:  mov rdx, r_ptr
    0x52,                                     // 3:  push rdx
    0x48, 0x8B, 0x82, 0,0,0,0,                // 4:  mov rax, [rdx + word_off*8]
    0x48, 0xBA, 0,0,0,0,0,0,0,0,              // 11: movabs rdx, mask64
    0x48, 0xC1, 0xE2, 0,                      // 21: shl rdx, bpos
    0x48, 0xF7, 0xD2,                         // 25: not rdx
    0x48, 0x21, 0xD0,                         // 28: and rax, rdx
    0x48, 0x89, 0xC2,                         // 31: mov rdx, r_src
    0x48, 0xB9, 0,0,0,0,0,0,0,0,              // 34: movabs rcx, mask64
    0x48, 0x21, 0xCA,                         // 44: and rdx, rcx
    0x48, 0xC1, 0xE2, 0,                      // 47: shl rdx, bpos
    0x48, 0x09, 0xD0,                         // 51: or rax, rdx
    0x5A,                                     // 54: pop rdx
    0x48, 0x89, 0x82, 0,0,0,0                 // 55: mov [rdx + word_off*8], rax
};

// [r_dst, r_ptr, idx_reg, meta(bbit|ebits<<8|word_off<<16), mask64]
static const uint8_t S_PBIT_GET[] = {
    0x48, 0x89, 0xC2,                         // 0:  mov rdx, r_ptr
    0x48, 0x8B, 0x82, 0,0,0,0,                // 3:  mov rax, [rdx + word_off*8]
    0x48, 0x89, 0xC1,                         // 10: mov rcx, idx_reg
    0x48, 0x6B, 0xC9, 0,                      // 13: imul rcx, rcx, ebits
    0x48, 0x83, 0xC1, 0,                      // 17: add rcx, bbit
    0x48, 0xD3, 0xE8,                         // 21: shr rax, cl
    0x48, 0xBA, 0,0,0,0,0,0,0,0,              // 24: movabs rdx, mask64
    0x48, 0x21, 0xD0,                         // 34: and rax, rdx
    0x48, 0x89, 0xC0                          // 37: mov r_dst, rax
};

// [r_ptr, idx_reg, r_src, meta, mask64]
static const uint8_t S_PBIT_SET[] = {
    0x40, 0x50,                               // 0:  push r_src
    0x48, 0x89, 0xC2,                         // 2:  mov rdx, r_ptr
    0x52,                                     // 5:  push rdx
    0x48, 0x8B, 0x82, 0,0,0,0,                // 6:  mov rax, [rdx + word_off*8]
    0x48, 0x89, 0xC1,                         // 13: mov rcx, idx_reg
    0x48, 0x6B, 0xC9, 0,                      // 16: imul rcx, rcx, ebits
    0x48, 0x83, 0xC1, 0,                      // 20: add rcx, bbit
    0x48, 0xBA, 0,0,0,0,0,0,0,0,              // 24: movabs rdx, mask64
    0x48, 0xD3, 0xE2,                         // 34: shl rdx, cl
    0x48, 0xF7, 0xD2,                         // 37: not rdx
    0x48, 0x21, 0xD0,                         // 40: and rax, rdx
    0x50,                                     // 43: push rax
    0x48, 0x8B, 0x54, 0x24, 0x10,             // 44: mov rdx, [rsp+16]
    0x48, 0xB8, 0,0,0,0,0,0,0,0,              // 49: movabs rax, mask64
    0x48, 0x21, 0xC2,                         // 59: and rdx, rax
    0x48, 0xD3, 0xE2,                         // 62: shl rdx, cl
    0x58,                                     // 65: pop rax
    0x48, 0x09, 0xD0,                         // 66: or rax, rdx
    0x5A,                                     // 69: pop rdx
    0x48, 0x89, 0x82, 0,0,0,0,                // 70: mov [rdx + word_off*8], rax
    0x48, 0x83, 0xC4, 0x08                    // 77: add rsp, 8
};

static const uint8_t S_ARR_GET[] = {
    0x48, 0x89, 0xC0,                         // 0:  mov rax, r_ptr
    0x48, 0x89, 0xC2,                         // 3:  mov rdx, idx_reg
    0x48, 0x8B, 0x04, 0xD0,                   // 6:  mov rax, [rax + rdx*8]
    0x48, 0x89, 0xC0                          // 10: mov r_dst, rax
};

static const uint8_t S_ARR_SET[] = {
    0x40, 0x50,                               // 0:  push r_src
    0x48, 0x89, 0xC0,                         // 2:  mov rax, r_ptr
    0x48, 0x89, 0xC2,                         // 5:  mov rdx, idx_reg
    0x59,                                     // 8:  pop rcx
    0x48, 0x89, 0x0C, 0xD0                    // 9:  mov [rax + rdx*8], rcx
};

static const uint8_t S_LEN_ARR[] = {
    0x48, 0x89, 0xC2,                         // 0:  mov rdx, r_ptr
    0x48, 0x8B, 0x42, 0xF8                    // 3:  mov r_dst, [rdx - 8]
};

} // namespace Geemeth