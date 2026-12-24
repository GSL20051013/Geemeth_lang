#pragma once
#include <cstdint>

namespace Geemeth {

enum PatchKind : uint8_t {
    PATCH_NONE = 0,
    PATCH_REX_R,
    PATCH_REX_B,
    PATCH_REX_X,
    PATCH_MODRM_REG,
    PATCH_MODRM_RM,
    PATCH_SIB_INDEX,
    PATCH_SIB_BASE,
    PATCH_OP_ADD_REG,
    PATCH_IMM8,
    PATCH_IMM32,
    PATCH_IMM64,
    PATCH_DISP32_CTX,
    PATCH_REL32_JMP,
    PATCH_META_BYTE0,
    PATCH_META_BYTE1,
    PATCH_META_DISP32_HI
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

struct FixedStencil {
    const uint8_t* bytes;
    uint8_t        length;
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
    OP_LEA_FRAME,
    OP_LOAD_PTR_OFF,
    OP_STORE_PTR_OFF,
    OP_GET_BIT_CONST,
    OP_SET_BIT_CONST,
    OP_PBIT_GET,
    OP_PBIT_SET,
    OP_ARR_GET,
    OP_ARR_SET,
    OP_LEN_ARR,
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
    OP_CALL_I64_2,
    OP_RET_VAL,
    OP_RET_VOID,
    // 65..88: Legacy GP-Float & ShortString (str8)
    OP_FADD_RR,
    OP_FSUB_RR,
    OP_FMUL_RR,
    OP_FDIV_RR,
    OP_FNEG_R,
    OP_FSQRT_R,
    OP_I2F_R,
    OP_F2I_R,
    OP_FCMP_JE,
    OP_FCMP_JNE,
    OP_FCMP_JB,
    OP_FCMP_JBE,
    OP_FCMP_JA,
    OP_FCMP_JAE,
    OP_FTEST_JZ,
    OP_FTEST_JNZ,
    OP_FSET_EQ,
    OP_FSET_NE,
    OP_FSET_LT,
    OP_FSET_LE,
    OP_FSET_GT,
    OP_FSET_GE,
    OP_STR8_GET,
    OP_CALL_I64_1,
    // 89..97: Fused & Branchless U31 Fast-Path Stencils
    OP_ADD3_RR,
    OP_DIV_CONST_U32_FAST,
    OP_MOD_CONST_U32_FAST,
    OP_MOD_CONST_INPLACE_FAST,
    OP_MOD_POW2_U32_FAST,
    OP_MOD_Z_JMP_FAST,
    OP_MOD_NZ_JMP_FAST,
    OP_PTR_ARR_GET,
    OP_PTR_ARR_SET,
    // 98..126: Direct XMM-Register Float Stencils (Zero GP<->XMM Roundtrips)
    OP_XMOV_RR,
    OP_XADD_RR,
    OP_XSUB_RR,
    OP_XMUL_RR,
    OP_XDIV_RR,
    OP_XNEG_R,
    OP_XSQRT_R,
    OP_XLOAD_IMM,
    OP_XLOAD_MEM,
    OP_XSTORE_MEM,
    OP_XI2F_R,
    OP_XF2I_R,
    OP_X2GP,
    OP_GP2X,
    OP_XCMP_JE,
    OP_XCMP_JNE,
    OP_XCMP_JB,
    OP_XCMP_JBE,
    OP_XCMP_JA,
    OP_XCMP_JAE,
    OP_XTEST_JZ,
    OP_XTEST_JNZ,
    OP_XSET_EQ,
    OP_XSET_NE,
    OP_XSET_LT,
    OP_XSET_LE,
    OP_XSET_GT,
    OP_XSET_GE,
    OP_XRET_VAL
};

} // namespace Geemeth