#pragma once
#include <cstdint>

namespace Geemeth {

enum PatchKind : uint8_t {
    PATCH_NONE = 0,
    PATCH_REX_R,      // |= ((reg >> 3) & 1) << 2
    PATCH_REX_B,      // |= (rm >> 3) & 1
    PATCH_MODRM_REG,  // |= (reg & 7) << 3
    PATCH_MODRM_RM,   // |= (rm & 7)
    PATCH_OP_ADD_REG, // += (reg & 7)
    PATCH_IMM8,       // 1-byte immediate
    PATCH_IMM32,      // 4-byte immediate
    PATCH_IMM64,      // 8-byte immediate / pointer
    PATCH_DISP32_CTX, // 4-byte frame offset (val * 8)
    PATCH_REL32_JMP   // 4-byte relative jump to target BytecodeLine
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
    PatchReloc     relocs[12];
};

// Prologue / Epilogue save RBX (frame ptr) + RBP, R12..R15 (5 hot variable regs)
// Maintains 16-byte RSP alignment (+ 32B Win64 shadow space)
#if defined(_WIN32)
static const uint8_t S_PROLOGUE[] = {
    0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x83, 0xEC, 0x28,
    0x48, 0x89, 0xCB
};
static const uint8_t S_EPILOGUE[] = {
    0x48, 0x83, 0xC4, 0x28,
    0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B,
    0xC3
};
#else
static const uint8_t S_PROLOGUE[] = {
    0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x83, 0xEC, 0x08,
    0x48, 0x89, 0xFB
};
static const uint8_t S_EPILOGUE[] = {
    0x48, 0x83, 0xC4, 0x08,
    0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B,
    0xC3
};
#endif

// Register & Immediate Stencils
static const uint8_t S_LOAD_IMM32_R[] = { 0x40, 0xB8, 0,0,0,0 };               // mov r32_dst, imm32 (zero-extends)
static const uint8_t S_LOAD_IMM_R[]   = { 0x48, 0xB8, 0,0,0,0,0,0,0,0 };       // movabs r_dst, imm64
static const uint8_t S_MOV_RR[]       = { 0x48, 0x89, 0xC0 };                  // mov r_dst, r_src
static const uint8_t S_ADD_RR[]       = { 0x48, 0x01, 0xC0 };                  // add r_dst, r_src
static const uint8_t S_SUB_RR[]       = { 0x48, 0x29, 0xC0 };                  // sub r_dst, r_src
static const uint8_t S_ADD_RI8[]      = { 0x48, 0x83, 0xC0, 0 };               // add r_dst, imm8
static const uint8_t S_ADD_RI32[]     = { 0x48, 0x81, 0xC0, 0,0,0,0 };         // add r_dst, imm32
static const uint8_t S_MUL_RR[]       = { 0x48, 0x0F, 0xAF, 0xC0 };            // imul r_dst, r_src
static const uint8_t S_NEG_R[]        = { 0x48, 0x89, 0xC0, 0x48, 0xF7, 0xD8 };// mov dst, src; neg dst

// Variable Divisor (32-bit unsigned fast-path + 64-bit signed fallback)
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

// Constant Divisor Strength Reduction (Multiply-by-Reciprocal, 0 hardware DIVs on u32!)
// Operands: [r_dst, r_a, C (imm32), M = ceil(2^64 / C) (imm64)]
static const uint8_t S_DIV_CONST_U32[] = {
    0x48, 0x89, 0xC0,                         // 0:  mov rax, r_a
    0x48, 0x89, 0xC1,                         // 3:  mov rcx, rax
    0x48, 0x89, 0xC2,                         // 6:  mov rdx, rax
    0x48, 0xC1, 0xEA, 0x20,                   // 9:  shr rdx, 32
    0x75, 0x11,                               // 13: jnz +17 (to 32)
    0x48, 0xBA, 0,0,0,0,0,0,0,0,              // 15: movabs rdx, M
    0x48, 0xF7, 0xE2,                         // 25: mul rdx (RDX = floor(a / C))
    0x89, 0xD0,                               // 28: mov eax, edx
    0xEB, 0x0F,                               // 30: jmp +15 (to 47)
    0x48, 0x89, 0xC8,                         // 32: mov rax, rcx (slow64)
    0x48, 0xC7, 0xC1, 0,0,0,0,                // 35: mov rcx, C
    0x48, 0x99,                               // 42: cqo
    0x48, 0xF7, 0xF9,                         // 44: idiv rcx
    0x48, 0x89, 0xC0                          // 47: mov r_dst, rax
};

static const uint8_t S_MOD_CONST_U32[] = {
    0x48, 0x89, 0xC0,                         // 0:  mov rax, r_a
    0x48, 0x89, 0xC1,                         // 3:  mov rcx, rax
    0x48, 0x89, 0xC2,                         // 6:  mov rdx, rax
    0x48, 0xC1, 0xEA, 0x20,                   // 9:  shr rdx, 32
    0x75, 0x1A,                               // 13: jnz +26 (to 41)
    0x48, 0xBA, 0,0,0,0,0,0,0,0,              // 15: movabs rdx, M
    0x48, 0xF7, 0xE2,                         // 25: mul rdx (RDX = floor(a / C))
    0x48, 0x69, 0xD2, 0,0,0,0,                // 28: imul rdx, rdx, C
    0x29, 0xD1,                               // 35: sub ecx, edx
    0x89, 0xC8,                               // 37: mov eax, ecx
    0xEB, 0x12,                               // 39: jmp +18 (to 59)
    0x48, 0x89, 0xC8,                         // 41: mov rax, rcx (slow64)
    0x48, 0xC7, 0xC1, 0,0,0,0,                // 44: mov rcx, C
    0x48, 0x99,                               // 51: cqo
    0x48, 0xF7, 0xF9,                         // 53: idiv rcx
    0x48, 0x89, 0xD0,                         // 56: mov rax, rdx
    0x48, 0x89, 0xC0                          // 59: mov r_dst, rax
};

// Memory Frame Bridges
static const uint8_t S_LOAD_MEM[]  = { 0x48, 0x8B, 0x83, 0,0,0,0 };
static const uint8_t S_STORE_MEM[] = { 0x48, 0x89, 0x83, 0,0,0,0 };

// Fused Compare-and-Jump (Reg vs Reg)
#define DEFINE_CMP_JCC(name, cc) \
static const uint8_t name[] = { 0x48, 0x39, 0xC0, 0x0F, cc, 0,0,0,0 }

DEFINE_CMP_JCC(S_CMP_JE,  0x84);
DEFINE_CMP_JCC(S_CMP_JNE, 0x85);
DEFINE_CMP_JCC(S_CMP_JL,  0x8C);
DEFINE_CMP_JCC(S_CMP_JLE, 0x8E);
DEFINE_CMP_JCC(S_CMP_JG,  0x8F);
DEFINE_CMP_JCC(S_CMP_JGE, 0x8D);

// Fused Compare-and-Jump (Reg vs Imm32)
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

// Materialized Compare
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

// Call & I/O Bridges (preserve R8..R11 across calls)
static const uint8_t S_INPUT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};

#if defined(_WIN32)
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
static const uint8_t S_PRINT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x89, 0xC7,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_PRINT_STR[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xBF, 0,0,0,0,0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_CALL[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x8D, 0xBB, 0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0x48, 0x8B, 0x00,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};
#endif

static const uint8_t S_CALL_VOID[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};

static const uint8_t S_RET_VAL[] = {
    0x48, 0x89, 0xC0,
#if defined(_WIN32)
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#else
    0x48, 0x83, 0xC4, 0x08, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#endif
};

static const uint8_t S_RET_VOID[] = {
    0x31, 0xC0,
#if defined(_WIN32)
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#else
    0x48, 0x83, 0xC4, 0x08, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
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
    OP_DIV_RR,
    OP_MOD_RR,
    OP_DIV_CONST_U32,
    OP_MOD_CONST_U32,
    OP_NEG_R,
    OP_LOAD_MEM,
    OP_STORE_MEM,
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
    { S_LOAD_IMM32_R,  sizeof(S_LOAD_IMM32_R),  3, { {0, PATCH_REX_B, 0}, {1, PATCH_OP_ADD_REG, 0}, {2, PATCH_IMM32, 1} } },
    { S_LOAD_IMM_R,    sizeof(S_LOAD_IMM_R),    3, { {0, PATCH_REX_B, 0}, {1, PATCH_OP_ADD_REG, 0}, {2, PATCH_IMM64, 1} } },
    { S_MOV_RR,        sizeof(S_MOV_RR),        4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_ADD_RR,        sizeof(S_ADD_RR),        4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_SUB_RR,        sizeof(S_SUB_RR),        4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_ADD_RI8,       sizeof(S_ADD_RI8),       3, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM8, 1} } },
    { S_ADD_RI32,      sizeof(S_ADD_RI32),      3, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1} } },
    { S_MUL_RR,        sizeof(S_MUL_RR),        4, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 1}, {3, PATCH_MODRM_REG, 0}, {3, PATCH_MODRM_RM, 1} } },
    { S_DIV_RR,        sizeof(S_DIV_RR),       10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_REX_R, 2}, {8, PATCH_MODRM_REG, 2}, {17, PATCH_REX_B, 2}, {19, PATCH_MODRM_RM, 2}, {24, PATCH_REX_B, 2}, {26, PATCH_MODRM_RM, 2}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_MOD_RR,        sizeof(S_MOD_RR),       10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_REX_R, 2}, {8, PATCH_MODRM_REG, 2}, {17, PATCH_REX_B, 2}, {19, PATCH_MODRM_RM, 2}, {24, PATCH_REX_B, 2}, {26, PATCH_MODRM_RM, 2}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_DIV_CONST_U32, sizeof(S_DIV_CONST_U32), 6, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {17, PATCH_IMM64, 3}, {38, PATCH_IMM32, 2}, {47, PATCH_REX_B, 0}, {49, PATCH_MODRM_RM, 0} } },
    { S_MOD_CONST_U32, sizeof(S_MOD_CONST_U32), 7, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {17, PATCH_IMM64, 3}, {31, PATCH_IMM32, 2}, {47, PATCH_IMM32, 2}, {59, PATCH_REX_B, 0}, {61, PATCH_MODRM_RM, 0} } },
    { S_NEG_R,         sizeof(S_NEG_R),         6, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_B, 0}, {5, PATCH_MODRM_RM, 0} } },
    { S_LOAD_MEM,      sizeof(S_LOAD_MEM),      3, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {3, PATCH_DISP32_CTX, 1} } },
    { S_STORE_MEM,     sizeof(S_STORE_MEM),     3, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_DISP32_CTX, 0} } },
    { S_CMP_JE,        sizeof(S_CMP_JE),        5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JNE,       sizeof(S_CMP_JNE),       5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JL,        sizeof(S_CMP_JL),        5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JLE,       sizeof(S_CMP_JLE),       5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JG,        sizeof(S_CMP_JG),        5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JGE,       sizeof(S_CMP_JGE),       5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JE,     sizeof(S_CMP_RI_JE),     4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JNE,    sizeof(S_CMP_RI_JNE),    4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JL,     sizeof(S_CMP_RI_JL),     4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JLE,    sizeof(S_CMP_RI_JLE),    4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JG,     sizeof(S_CMP_RI_JG),     4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_CMP_RI_JGE,    sizeof(S_CMP_RI_JGE),    4, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {9, PATCH_REL32_JMP, 2} } },
    { S_TEST_JZ,       sizeof(S_TEST_JZ),       5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 0}, {5, PATCH_REL32_JMP, 1} } },
    { S_TEST_JNZ,      sizeof(S_TEST_JNZ),      5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 0}, {5, PATCH_REL32_JMP, 1} } },
    { S_SET_EQ,        sizeof(S_SET_EQ),        6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_NE,        sizeof(S_SET_NE),        6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_LT,        sizeof(S_SET_LT),        6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_LE,        sizeof(S_SET_LE),        6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_GT,        sizeof(S_SET_GT),        6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_GE,        sizeof(S_SET_GE),        6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_NOT_R,         sizeof(S_NOT_R),         6, { {0, PATCH_REX_R, 1}, {0, PATCH_REX_B, 1}, {2, PATCH_MODRM_REG, 1}, {2, PATCH_MODRM_RM, 1}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_JMP,           sizeof(S_JMP),           1, { {1, PATCH_REL32_JMP, 0} } },
    { S_INPUT_I64,     sizeof(S_INPUT_I64),     3, { {10, PATCH_IMM64, 0}, {28, PATCH_REX_B, 1}, {30, PATCH_MODRM_RM, 1} } },
    { S_PRINT_I64,     sizeof(S_PRINT_I64),     3, { {8, PATCH_REX_R, 0}, {10, PATCH_MODRM_REG, 0}, {13, PATCH_IMM64, 1} } },
    { S_PRINT_STR,     sizeof(S_PRINT_STR),     2, { {10, PATCH_IMM64, 0}, {20, PATCH_IMM64, 1} } },
    { S_CALL_VOID,     sizeof(S_CALL_VOID),     1, { {10, PATCH_IMM64, 0} } },
    { S_CALL,          sizeof(S_CALL),          4, { {11, PATCH_DISP32_CTX, 0}, {17, PATCH_IMM64, 1}, {38, PATCH_REX_B, 2}, {40, PATCH_MODRM_RM, 2} } },
    { S_RET_VAL,       sizeof(S_RET_VAL),       2, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0} } },
    { S_RET_VOID,      sizeof(S_RET_VOID),      0, {} }
};

} // namespace Geemeth