#pragma once
#include <cstdint>

namespace Geemeth {

enum PatchKind : uint8_t {
    PATCH_NONE = 0,
    PATCH_REX_R,
    PATCH_REX_B,
    PATCH_MODRM_REG,
    PATCH_MODRM_RM,
    PATCH_OP_ADD_REG,
    PATCH_IMM8,
    PATCH_IMM32,
    PATCH_IMM64,
    PATCH_DISP32_CTX,
    PATCH_REL32_JMP
};

struct PatchReloc {
    uint8_t   code_offset;
    PatchKind kind;
    uint8_t   operand_idx;
};

struct StencilEntry {
    const uint8_t* bytes;
    uint8_t        length;
    uint8_t        reloc_count;
    PatchReloc     relocs[20];
};

#if defined(_WIN32)
static const uint8_t S_PROLOGUE[] = {
    0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x83, 0xEC, 0x28,
    0x48, 0x89, 0xCB
};
static const uint8_t S_EPILOGUE[] = {
    0x48, 0x83, 0xC4, 0x28,
    0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B,
    0xC3
};
#else
static const uint8_t S_PROLOGUE[] = {
    0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x83, 0xEC, 0x08,
    0x48, 0x89, 0xFB
};
static const uint8_t S_EPILOGUE[] = {
    0x48, 0x83, 0xC4, 0x08,
    0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B,
    0xC3
};
#endif

static const uint8_t S_LOAD_IMM32_R[] = { 0x40, 0xB8, 0,0,0,0 };
static const uint8_t S_LOAD_IMM_R[]   = { 0x48, 0xB8, 0,0,0,0,0,0,0,0 };
static const uint8_t S_MOV_RR[]       = { 0x48, 0x89, 0xC0 };
static const uint8_t S_ADD_RR[]       = { 0x48, 0x01, 0xC0 };
static const uint8_t S_SUB_RR[]       = { 0x48, 0x29, 0xC0 };
static const uint8_t S_ADD_RI8[]      = { 0x48, 0x83, 0xC0, 0 };
static const uint8_t S_ADD_RI32[]     = { 0x48, 0x81, 0xC0, 0,0,0,0 };
static const uint8_t S_MUL_RR[]       = { 0x48, 0x0F, 0xAF, 0xC0 };
static const uint8_t S_MUL_RI32[]     = { 0x48, 0x69, 0xC0, 0,0,0,0 };
static const uint8_t S_NEG_R[]        = { 0x48, 0x89, 0xC0, 0x48, 0xF7, 0xD8 };

static const uint8_t S_DIV_RR[] = {
    0x48, 0x89, 0xC0, 0x48, 0x89, 0xC2, 0x48, 0x09, 0xC2, 0x48, 0xC1, 0xEA, 0x20,
    0x75, 0x07, 0x31, 0xD2, 0x40, 0xF7, 0xF0, 0xEB, 0x05,
    0x48, 0x99, 0x48, 0xF7, 0xF8,
    0x48, 0x89, 0xC0
};

static const uint8_t S_MOD_RR[] = {
    0x48, 0x89, 0xC0, 0x48, 0x89, 0xC2, 0x48, 0x09, 0xC2, 0x48, 0xC1, 0xEA, 0x20,
    0x75, 0x07, 0x31, 0xD2, 0x40, 0xF7, 0xF0, 0xEB, 0x05,
    0x48, 0x99, 0x48, 0xF7, 0xF8,
    0x48, 0x89, 0xD0
};

// Fast 32-bit Magic Multiplier Div/Mod: [r_dst, r_a, C, M32, k]
static const uint8_t S_DIV_CONST_U32[] = {
    0x48, 0x89, 0xC2,             // 0:  mov rdx, r_a
    0x48, 0xC1, 0xEA, 0x1F,       // 3:  shr rdx, 31
    0x75, 0x12,                   // 7:  jnz +18 (to 27)
    0xB8, 0,0,0,0,                // 9:  mov eax, M32
    0x48, 0x0F, 0xAF, 0xC0,       // 14: imul rax, r_a
    0x48, 0xC1, 0xE8, 0,          // 18: shr rax, k
    0x48, 0x89, 0xC0,             // 22: mov r_dst, rax
    0xEB, 0x12,                   // 25: jmp +18 (to 45)
    0x48, 0x89, 0xC0,             // 27: mov rax, r_a
    0x48, 0xC7, 0xC1, 0,0,0,0,    // 30: mov rcx, C
    0x48, 0x99,                   // 37: cqo
    0x48, 0xF7, 0xF9,             // 39: idiv rcx
    0x48, 0x89, 0xC0              // 42: mov r_dst, rax
};

// [r_dst, r_a, C, M32, k]
static const uint8_t S_MOD_CONST_U32[] = {
    0x48, 0x89, 0xC2,             // 0:  mov rdx, r_a
    0x48, 0xC1, 0xEA, 0x1F,       // 3:  shr rdx, 31
    0x75, 0x1B,                   // 7:  jnz +27 (to 36)
    0xB8, 0,0,0,0,                // 9:  mov eax, M32
    0x48, 0x0F, 0xAF, 0xC0,       // 14: imul rax, r_a
    0x48, 0xC1, 0xE8, 0,          // 18: shr rax, k
    0x69, 0xC0, 0,0,0,0,          // 22: imul eax, eax, C
    0x48, 0x89, 0xC0,             // 28: mov r_dst, r_a
    0x48, 0x29, 0xC0,             // 31: sub r_dst, rax
    0xEB, 0x15,                   // 34: jmp +21 (to 57)
    0x48, 0x89, 0xC0,             // 36: mov rax, r_a
    0x48, 0xC7, 0xC1, 0,0,0,0,    // 39: mov rcx, C
    0x48, 0x99,                   // 46: cqo
    0x48, 0xF7, 0xF9,             // 48: idiv rcx
    0x48, 0x89, 0xD0,             // 51: mov rax, rdx
    0x48, 0x89, 0xC0              // 54: mov r_dst, rax
};

// In-place Mod (r_dst == r_a): [r_a, C, M32, k]
static const uint8_t S_MOD_CONST_INPLACE[] = {
    0x48, 0x89, 0xC2,             // 0:  mov rdx, r_a
    0x48, 0xC1, 0xEA, 0x1F,       // 3:  shr rdx, 31
    0x75, 0x18,                   // 7:  jnz +24 (to 33)
    0xB8, 0,0,0,0,                // 9:  mov eax, M32
    0x48, 0x0F, 0xAF, 0xC0,       // 14: imul rax, r_a
    0x48, 0xC1, 0xE8, 0,          // 18: shr rax, k
    0x69, 0xC0, 0,0,0,0,          // 22: imul eax, eax, C
    0x48, 0x29, 0xC0,             // 28: sub r_a, rax
    0xEB, 0x15,                   // 31: jmp +21 (to 54)
    0x48, 0x89, 0xC0,             // 33: mov rax, r_a
    0x48, 0xC7, 0xC1, 0,0,0,0,    // 36: mov rcx, C
    0x48, 0x99,                   // 43: cqo
    0x48, 0xF7, 0xF9,             // 45: idiv rcx
    0x48, 0x89, 0xD0,             // 48: mov rax, rdx
    0x48, 0x89, 0xC0              // 51: mov r_a, rax
};

// Power-of-2 Modulo: [r_dst, r_a, mask32, C]
static const uint8_t S_MOD_POW2_U32[] = {
    0x48, 0x89, 0xC2,             // 0:  mov rdx, r_a
    0x48, 0xC1, 0xEA, 0x3F,       // 3:  shr rdx, 63
    0x75, 0x0C,                   // 7:  jnz +12 (to 21)
    0x48, 0x89, 0xC0,             // 9:  mov r_dst, r_a
    0x48, 0x81, 0xE0, 0,0,0,0,    // 12: and r_dst, mask32
    0xEB, 0x15,                   // 19: jmp +21 (to 42)
    0x48, 0x89, 0xC0,             // 21: mov rax, r_a
    0x48, 0xC7, 0xC1, 0,0,0,0,    // 24: mov rcx, C
    0x48, 0x99,                   // 31: cqo
    0x48, 0xF7, 0xF9,             // 33: idiv rcx
    0x48, 0x89, 0xD0,             // 36: mov rax, rdx
    0x48, 0x89, 0xC0              // 39: mov r_dst, rax
};

// Granlund Divisibility Check (single branch on 99.9% hot path!)
// Operands: [r_a, C, inv, max_q, target_line]
static const uint8_t S_MOD_Z_JMP[] = {
    0x48, 0x89, 0xC2,                         // 0:  mov rdx, r_a
    0x48, 0xC1, 0xEA, 0x20,                   // 3:  shr rdx, 32
    0x75, 0x14,                               // 7:  jnz +20 (to 29)
    0x40, 0x69, 0xC0, 0,0,0,0,                // 9:  imul eax, r_a32, inv
    0x3D, 0,0,0,0,                            // 16: cmp eax, max_q
    0x0F, 0x86, 0,0,0,0,                      // 21: jbe target
    0xEB, 0x18,                               // 27: jmp +24 (to 53)
    0x48, 0x89, 0xC0,                         // 29: mov rax, r_a
    0x48, 0xC7, 0xC1, 0,0,0,0,                // 32: mov rcx, C
    0x48, 0x99,                               // 39: cqo
    0x48, 0xF7, 0xF9,                         // 41: idiv rcx
    0x48, 0x85, 0xD2,                         // 44: test rdx, rdx
    0x0F, 0x84, 0,0,0,0                       // 47: jz target
};

static const uint8_t S_MOD_NZ_JMP[] = {
    0x48, 0x89, 0xC2,                         // 0:  mov rdx, r_a
    0x48, 0xC1, 0xEA, 0x20,                   // 3:  shr rdx, 32
    0x75, 0x14,                               // 7:  jnz +20 (to 29)
    0x40, 0x69, 0xC0, 0,0,0,0,                // 9:  imul eax, r_a32, inv
    0x3D, 0,0,0,0,                            // 16: cmp eax, max_q
    0x0F, 0x87, 0,0,0,0,                      // 21: ja target
    0xEB, 0x18,                               // 27: jmp +24 (to 53)
    0x48, 0x89, 0xC0,                         // 29: mov rax, r_a
    0x48, 0xC7, 0xC1, 0,0,0,0,                // 32: mov rcx, C
    0x48, 0x99,                               // 39: cqo
    0x48, 0xF7, 0xF9,                         // 41: idiv rcx
    0x48, 0x85, 0xD2,                         // 44: test rdx, rdx
    0x0F, 0x85, 0,0,0,0                       // 47: jnz target
};

static const uint8_t S_TEST_MASK_JZ[]  = { 0x48, 0xF7, 0xC0, 0,0,0,0, 0x0F, 0x84, 0,0,0,0 };
static const uint8_t S_TEST_MASK_JNZ[] = { 0x48, 0xF7, 0xC0, 0,0,0,0, 0x0F, 0x85, 0,0,0,0 };

static const uint8_t S_LOAD_MEM[]    = { 0x48, 0x8B, 0x83, 0,0,0,0 };
static const uint8_t S_STORE_MEM[]   = { 0x48, 0x89, 0x83, 0,0,0,0 };
static const uint8_t S_ADD_MEM_I8[]  = { 0x48, 0x83, 0x83, 0,0,0,0, 0 };

#define DEFINE_CMP_JCC(name, cc) \
static const uint8_t name[] = { 0x48, 0x39, 0xC0, 0x0F, cc, 0,0,0,0 }

DEFINE_CMP_JCC(S_CMP_JE,  0x84);
DEFINE_CMP_JCC(S_CMP_JNE, 0x85);
DEFINE_CMP_JCC(S_CMP_JL,  0x8C);
DEFINE_CMP_JCC(S_CMP_JLE, 0x8E);
DEFINE_CMP_JCC(S_CMP_JG,  0x8F);
DEFINE_CMP_JCC(S_CMP_JGE, 0x8D);

#define DEFINE_CMP_RI_JCC(name, cc) \
static const uint8_t name[] = { 0x48, 0x81, 0xF8, 0,0,0,0, 0x0F, cc, 0,0,0,0 }

DEFINE_CMP_RI_JCC(S_CMP_RI_JE,  0x84);
DEFINE_CMP_RI_JCC(S_CMP_RI_JNE, 0x85);
DEFINE_CMP_RI_JCC(S_CMP_RI_JL,  0x8C);
DEFINE_CMP_RI_JCC(S_CMP_RI_JLE, 0x8E);
DEFINE_CMP_RI_JCC(S_CMP_RI_JG,  0x8F);
DEFINE_CMP_RI_JCC(S_CMP_RI_JGE, 0x8D);

static const uint8_t S_TEST_JZ[]  = { 0x48, 0x85, 0xC0, 0x0F, 0x84, 0,0,0,0 };
static const uint8_t S_TEST_JNZ[] = { 0x48, 0x85, 0xC0, 0x0F, 0x85, 0,0,0,0 };

#define DEFINE_CMP_SET(name, cc) \
static const uint8_t name[] = { 0x48, 0x39, 0xC0, 0x0F, cc, 0xC0, 0x48, 0x0F, 0xB6, 0xC0 }

DEFINE_CMP_SET(S_SET_EQ, 0x94);
DEFINE_CMP_SET(S_SET_NE, 0x95);
DEFINE_CMP_SET(S_SET_LT, 0x9C);
DEFINE_CMP_SET(S_SET_LE, 0x9E);
DEFINE_CMP_SET(S_SET_GT, 0x9F);
DEFINE_CMP_SET(S_SET_GE, 0x9D);

static const uint8_t S_NOT_R[] = { 0x48, 0x85, 0xC0, 0x0F, 0x94, 0xC0, 0x48, 0x0F, 0xB6, 0xC0 };
static const uint8_t S_JMP[]   = { 0xE9, 0,0,0,0 };

#if defined(_WIN32)
static const uint8_t S_INPUT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};
static const uint8_t S_PRINT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x89, 0xC1,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_PRINT_STR[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB9, 0,0,0,0,0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_CALL_VOID[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_CALL[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x8D, 0x8B, 0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0x48, 0x8B, 0x00,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};
#else
static const uint8_t S_INPUT_I64[] = {
    0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5F, 0x5E,
    0x48, 0x89, 0xC0
};
static const uint8_t S_PRINT_I64[] = {
    0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x89, 0xC7,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5F, 0x5E
};
static const uint8_t S_PRINT_STR[] = {
    0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xBF, 0,0,0,0,0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5F, 0x5E
};
static const uint8_t S_CALL_VOID[] = {
    0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5F, 0x5E
};
static const uint8_t S_CALL[] = {
    0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x8D, 0xBB, 0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0x48, 0x8B, 0x00,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5F, 0x5E,
    0x48, 0x89, 0xC0
};
#endif

static const uint8_t S_RET_VAL[] = {
    0x48, 0x89, 0xC0,
#if defined(_WIN32)
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B, 0xC3
#else
    0x48, 0x83, 0xC4, 0x08, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B, 0xC3
#endif
};

static const uint8_t S_RET_VOID[] = {
    0x31, 0xC0,
#if defined(_WIN32)
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B, 0xC3
#else
    0x48, 0x83, 0xC4, 0x08, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5D, 0x5B, 0xC3
#endif
};

enum Opcode : uint8_t {
    OP_NONE = 0,
    OP_LOAD_IMM32_R,
    OP_LOAD_IMM_R,
    OP_MOV_RR,
    OP_ADD_RR,
    OP_SUB_RR,
    OP_ADD_RI8,
    OP_ADD_RI32,
    OP_MUL_RR,
    OP_MUL_RI32,
    OP_DIV_RR,
    OP_MOD_RR,
    OP_DIV_CONST_U32,
    OP_MOD_CONST_U32,
    OP_MOD_CONST_INPLACE,
    OP_MOD_POW2_U32,
    OP_MOD_Z_JMP,
    OP_MOD_NZ_JMP,
    OP_TEST_MASK_JZ,
    OP_TEST_MASK_JNZ,
    OP_NEG_R,
    OP_LOAD_MEM,
    OP_STORE_MEM,
    OP_ADD_MEM_I8,
    OP_CMP_JE,
    OP_CMP_JNE,
    OP_CMP_JL,
    OP_CMP_JLE,
    OP_CMP_JG,
    OP_CMP_JGE,
    OP_CMP_RI_JE,
    OP_CMP_RI_JNE,
    OP_CMP_RI_JL,
    OP_CMP_RI_JLE,
    OP_CMP_RI_JG,
    OP_CMP_RI_JGE,
    OP_TEST_JZ,
    OP_TEST_JNZ,
    OP_SET_EQ,
    OP_SET_NE,
    OP_SET_LT,
    OP_SET_LE,
    OP_SET_GT,
    OP_SET_GE,
    OP_NOT_R,
    OP_JMP,
    OP_INPUT_I64,
    OP_PRINT_I64,
    OP_PRINT_STR,
    OP_CALL_VOID,
    OP_CALL,
    OP_RET_VAL,
    OP_RET_VOID
};

inline const StencilEntry STENCIL_TABLE[256] = {
    {},
    { S_LOAD_IMM32_R,      sizeof(S_LOAD_IMM32_R),      3, { {0, PATCH_REX_B, 0}, {1, PATCH_OP_ADD_REG, 0}, {2, PATCH_IMM32, 1} } },
    { S_LOAD_IMM_R,        sizeof(S_LOAD_IMM_R),        3, { {0, PATCH_REX_B, 0}, {1, PATCH_OP_ADD_REG, 0}, {2, PATCH_IMM64, 1} } },
    { S_MOV_RR,            sizeof(S_MOV_RR),            4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_ADD_RR,            sizeof(S_ADD_RR),            4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_SUB_RR,            sizeof(S_SUB_RR),            4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_ADD_RI8,           sizeof(S_ADD_RI8),           3, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM8, 1} } },
    { S_ADD_RI32,          sizeof(S_ADD_RI32),          3, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1} } },
    { S_MUL_RR,            sizeof(S_MUL_RR),            4, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 1}, {3, PATCH_MODRM_REG, 0}, {3, PATCH_MODRM_RM, 1} } },
    { S_MUL_RI32,          sizeof(S_MUL_RI32),          5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 1}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 1}, {3, PATCH_IMM32, 2} } },
    { S_DIV_RR,            sizeof(S_DIV_RR),           10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_REX_R, 2}, {8, PATCH_MODRM_REG, 2}, {17, PATCH_REX_B, 2}, {19, PATCH_MODRM_RM, 2}, {24, PATCH_REX_B, 2}, {26, PATCH_MODRM_RM, 2}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_MOD_RR,            sizeof(S_MOD_RR),           10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_REX_R, 2}, {8, PATCH_MODRM_REG, 2}, {17, PATCH_REX_B, 2}, {19, PATCH_MODRM_RM, 2}, {24, PATCH_REX_B, 2}, {26, PATCH_MODRM_RM, 2}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_DIV_CONST_U32,     sizeof(S_DIV_CONST_U32),    13, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {10, PATCH_IMM32, 3}, {14, PATCH_REX_B, 1}, {17, PATCH_MODRM_RM, 1}, {21, PATCH_IMM8, 4}, {22, PATCH_REX_B, 0}, {24, PATCH_MODRM_RM, 0}, {27, PATCH_REX_R, 1}, {29, PATCH_MODRM_REG, 1}, {33, PATCH_IMM32, 2}, {42, PATCH_REX_B, 0}, {44, PATCH_MODRM_RM, 0} } },
    { S_MOD_CONST_U32,     sizeof(S_MOD_CONST_U32),    18, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {10, PATCH_IMM32, 3}, {14, PATCH_REX_B, 1}, {17, PATCH_MODRM_RM, 1}, {21, PATCH_IMM8, 4}, {24, PATCH_IMM32, 2}, {28, PATCH_REX_B, 0}, {28, PATCH_REX_R, 1}, {30, PATCH_MODRM_RM, 0}, {30, PATCH_MODRM_REG, 1}, {31, PATCH_REX_B, 0}, {33, PATCH_MODRM_RM, 0}, {36, PATCH_REX_R, 1}, {38, PATCH_MODRM_REG, 1}, {42, PATCH_IMM32, 2}, {54, PATCH_REX_B, 0}, {56, PATCH_MODRM_RM, 0} } },
    { S_MOD_CONST_INPLACE, sizeof(S_MOD_CONST_INPLACE),14, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {10, PATCH_IMM32, 2}, {14, PATCH_REX_B, 0}, {17, PATCH_MODRM_RM, 0}, {21, PATCH_IMM8, 3}, {24, PATCH_IMM32, 1}, {28, PATCH_REX_B, 0}, {30, PATCH_MODRM_RM, 0}, {33, PATCH_REX_R, 0}, {35, PATCH_MODRM_REG, 0}, {39, PATCH_IMM32, 1}, {51, PATCH_REX_B, 0}, {53, PATCH_MODRM_RM, 0} } },
    { S_MOD_POW2_U32,      sizeof(S_MOD_POW2_U32),     14, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {9, PATCH_REX_B, 0}, {9, PATCH_REX_R, 1}, {11, PATCH_MODRM_RM, 0}, {11, PATCH_MODRM_REG, 1}, {12, PATCH_REX_B, 0}, {14, PATCH_MODRM_RM, 0}, {15, PATCH_IMM32, 2}, {21, PATCH_REX_R, 1}, {23, PATCH_MODRM_REG, 1}, {27, PATCH_IMM32, 3}, {39, PATCH_REX_B, 0}, {41, PATCH_MODRM_RM, 0} } },
    { S_MOD_Z_JMP,         sizeof(S_MOD_Z_JMP),        11, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {9, PATCH_REX_B, 0}, {11, PATCH_MODRM_RM, 0}, {12, PATCH_IMM32, 2}, {17, PATCH_IMM32, 3}, {23, PATCH_REL32_JMP, 4}, {29, PATCH_REX_R, 0}, {31, PATCH_MODRM_REG, 0}, {35, PATCH_IMM32, 1}, {49, PATCH_REL32_JMP, 4} } },
    { S_MOD_NZ_JMP,        sizeof(S_MOD_NZ_JMP),       11, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {9, PATCH_REX_B, 0}, {11, PATCH_MODRM_RM, 0}, {12, PATCH_IMM32, 2}, {17, PATCH_IMM32, 3}, {23, PATCH_REL32_JMP, 4}, {29, PATCH_REX_R, 0}, {31, PATCH_MODRM_REG, 0}, {35, PATCH_IMM32, 1}, {49, PATCH_REL32_JMP, 4} } },
    { S_TEST_MASK_JZ,      sizeof(S_TEST_MASK_JZ),     4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_TEST_MASK_JNZ,     sizeof(S_TEST_MASK_JNZ),    4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_NEG_R,             sizeof(S_NEG_R),            6, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_B, 0}, {5, PATCH_MODRM_RM, 0} } },
    { S_LOAD_MEM,          sizeof(S_LOAD_MEM),         3, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {3, PATCH_DISP32_CTX, 1} } },
    { S_STORE_MEM,         sizeof(S_STORE_MEM),        3, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_DISP32_CTX, 0} } },
    { S_ADD_MEM_I8,        sizeof(S_ADD_MEM_I8),       2, { {3, PATCH_DISP32_CTX, 0}, {7, PATCH_IMM8, 1} } },
    { S_CMP_JE,            sizeof(S_CMP_JE),           5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JNE,           sizeof(S_CMP_JNE),          5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JL,            sizeof(S_CMP_JL),           5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JLE,           sizeof(S_CMP_JLE),          5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JG,            sizeof(S_CMP_JG),           5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JGE,           sizeof(S_CMP_JGE),          5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JE,         sizeof(S_CMP_RI_JE),        4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JNE,        sizeof(S_CMP_RI_JNE),       4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JL,         sizeof(S_CMP_RI_JL),        4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JLE,        sizeof(S_CMP_RI_JLE),       4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JG,         sizeof(S_CMP_RI_JG),        4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JGE,        sizeof(S_CMP_RI_JGE),       4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_TEST_JZ,           sizeof(S_TEST_JZ),          5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 0}, {5, PATCH_REL32_JMP, 1} } },
    { S_TEST_JNZ,          sizeof(S_TEST_JNZ),         5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 0}, {5, PATCH_REL32_JMP, 1} } },
    { S_SET_EQ,            sizeof(S_SET_EQ),           6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_NE,            sizeof(S_SET_NE),           6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_LT,            sizeof(S_SET_LT),           6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_LE,            sizeof(S_SET_LE),           6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_GT,            sizeof(S_SET_GT),           6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_GE,            sizeof(S_SET_GE),           6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_NOT_R,             sizeof(S_NOT_R),            6, { {0, PATCH_REX_R, 1}, {0, PATCH_REX_B, 1}, {2, PATCH_MODRM_REG, 1}, {2, PATCH_MODRM_RM, 1}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_JMP,               sizeof(S_JMP),              1, { {1, PATCH_REL32_JMP, 0} } },
#if defined(_WIN32)
    { S_INPUT_I64,         sizeof(S_INPUT_I64),        3, { {10, PATCH_IMM64, 0}, {28, PATCH_REX_B, 1}, {30, PATCH_MODRM_RM, 1} } },
    { S_PRINT_I64,         sizeof(S_PRINT_I64),        3, { {8, PATCH_REX_R, 0}, {10, PATCH_MODRM_REG, 0}, {13, PATCH_IMM64, 1} } },
    { S_PRINT_STR,         sizeof(S_PRINT_STR),        2, { {10, PATCH_IMM64, 0}, {20, PATCH_IMM64, 1} } },
    { S_CALL_VOID,         sizeof(S_CALL_VOID),        1, { {10, PATCH_IMM64, 0} } },
    { S_CALL,              sizeof(S_CALL),             4, { {11, PATCH_DISP32_CTX, 0}, {17, PATCH_IMM64, 1}, {38, PATCH_REX_B, 2}, {40, PATCH_MODRM_RM, 2} } },
#else
    { S_INPUT_I64,         sizeof(S_INPUT_I64),        3, { {12, PATCH_IMM64, 0}, {32, PATCH_REX_B, 1}, {34, PATCH_MODRM_RM, 1} } },
    { S_PRINT_I64,         sizeof(S_PRINT_I64),        3, { {10, PATCH_REX_R, 0}, {12, PATCH_MODRM_REG, 0}, {15, PATCH_IMM64, 1} } },
    { S_PRINT_STR,         sizeof(S_PRINT_STR),        2, { {12, PATCH_IMM64, 0}, {22, PATCH_IMM64, 1} } },
    { S_CALL_VOID,         sizeof(S_CALL_VOID),        1, { {12, PATCH_IMM64, 0} } },
    { S_CALL,              sizeof(S_CALL),             4, { {13, PATCH_DISP32_CTX, 0}, {19, PATCH_IMM64, 1}, {42, PATCH_REX_B, 2}, {44, PATCH_MODRM_RM, 2} } },
#endif
    { S_RET_VAL,           sizeof(S_RET_VAL),          2, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0} } },
    { S_RET_VOID,          sizeof(S_RET_VOID),         0, {} }
};

} // namespace Geemeth