#pragma once
#include "stencils_types.hpp"
#include "stencils_arith.hpp"
#include "stencils_mem.hpp"
#include "stencils_ctrl.hpp"

namespace Geemeth {

inline const FixedStencil PROLOGUE_TABLE[2][8] = {
    {
        { S_PROLOGUE_0_0, sizeof(S_PROLOGUE_0_0) },
        { S_PROLOGUE_0_1, sizeof(S_PROLOGUE_0_1) },
        { S_PROLOGUE_0_2, sizeof(S_PROLOGUE_0_2) },
        { S_PROLOGUE_0_3, sizeof(S_PROLOGUE_0_3) },
        { S_PROLOGUE_0_4, sizeof(S_PROLOGUE_0_4) },
        { S_PROLOGUE_0_5, sizeof(S_PROLOGUE_0_5) },
        { S_PROLOGUE_0_6, sizeof(S_PROLOGUE_0_6) },
        { S_PROLOGUE_0_7, sizeof(S_PROLOGUE_0_7) }
    },
    {
        { S_PROLOGUE_1_0, sizeof(S_PROLOGUE_1_0) },
        { S_PROLOGUE_1_1, sizeof(S_PROLOGUE_1_1) },
        { S_PROLOGUE_1_2, sizeof(S_PROLOGUE_1_2) },
        { S_PROLOGUE_1_3, sizeof(S_PROLOGUE_1_3) },
        { S_PROLOGUE_1_4, sizeof(S_PROLOGUE_1_4) },
        { S_PROLOGUE_1_5, sizeof(S_PROLOGUE_1_5) },
        { S_PROLOGUE_1_6, sizeof(S_PROLOGUE_1_6) },
        { S_PROLOGUE_1_7, sizeof(S_PROLOGUE_1_7) }
    }
};

inline const FixedStencil EPILOGUE_TABLE[2][8] = {
    {
        { S_EPILOGUE_0_0, sizeof(S_EPILOGUE_0_0) },
        { S_EPILOGUE_0_1, sizeof(S_EPILOGUE_0_1) },
        { S_EPILOGUE_0_2, sizeof(S_EPILOGUE_0_2) },
        { S_EPILOGUE_0_3, sizeof(S_EPILOGUE_0_3) },
        { S_EPILOGUE_0_4, sizeof(S_EPILOGUE_0_4) },
        { S_EPILOGUE_0_5, sizeof(S_EPILOGUE_0_5) },
        { S_EPILOGUE_0_6, sizeof(S_EPILOGUE_0_6) },
        { S_EPILOGUE_0_7, sizeof(S_EPILOGUE_0_7) }
    },
    {
        { S_EPILOGUE_1_0, sizeof(S_EPILOGUE_1_0) },
        { S_EPILOGUE_1_1, sizeof(S_EPILOGUE_1_1) },
        { S_EPILOGUE_1_2, sizeof(S_EPILOGUE_1_2) },
        { S_EPILOGUE_1_3, sizeof(S_EPILOGUE_1_3) },
        { S_EPILOGUE_1_4, sizeof(S_EPILOGUE_1_4) },
        { S_EPILOGUE_1_5, sizeof(S_EPILOGUE_1_5) },
        { S_EPILOGUE_1_6, sizeof(S_EPILOGUE_1_6) },
        { S_EPILOGUE_1_7, sizeof(S_EPILOGUE_1_7) }
    }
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
    { S_DIV_RR,            sizeof(S_DIV_RR),           14, { {0, PATCH_REX_R, 2}, {0, PATCH_REX_B, 2}, {2, PATCH_MODRM_REG, 2}, {2, PATCH_MODRM_RM, 2}, {9, PATCH_REX_R, 1}, {11, PATCH_MODRM_REG, 1}, {15, PATCH_REX_R, 2}, {17, PATCH_MODRM_REG, 2}, {26, PATCH_REX_B, 2}, {28, PATCH_MODRM_RM, 2}, {33, PATCH_REX_B, 2}, {35, PATCH_MODRM_RM, 2}, {36, PATCH_REX_B, 0}, {38, PATCH_MODRM_RM, 0} } },
    { S_MOD_RR,            sizeof(S_MOD_RR),           14, { {0, PATCH_REX_R, 2}, {0, PATCH_REX_B, 2}, {2, PATCH_MODRM_REG, 2}, {2, PATCH_MODRM_RM, 2}, {9, PATCH_REX_R, 1}, {11, PATCH_MODRM_REG, 1}, {15, PATCH_REX_R, 2}, {17, PATCH_MODRM_REG, 2}, {26, PATCH_REX_B, 2}, {28, PATCH_MODRM_RM, 2}, {33, PATCH_REX_B, 2}, {35, PATCH_MODRM_RM, 2}, {36, PATCH_REX_B, 0}, {38, PATCH_MODRM_RM, 0} } },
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
    { S_LEA_FRAME,         sizeof(S_LEA_FRAME),        3, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {3, PATCH_DISP32_CTX, 1} } },
    { S_LOAD_PTR_OFF,      sizeof(S_LOAD_PTR_OFF),     5, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_R, 0}, {5, PATCH_MODRM_REG, 0}, {6, PATCH_DISP32_CTX, 2} } },
    { S_STORE_PTR_OFF,     sizeof(S_STORE_PTR_OFF),    5, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {3, PATCH_REX_R, 2}, {5, PATCH_MODRM_REG, 2}, {6, PATCH_DISP32_CTX, 1} } },
    { S_GET_BIT_CONST,     sizeof(S_GET_BIT_CONST),    7, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_DISP32_CTX, 2}, {13, PATCH_IMM8, 3}, {16, PATCH_IMM64, 4}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_SET_BIT_CONST,     sizeof(S_SET_BIT_CONST),   10, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {7, PATCH_DISP32_CTX, 1}, {13, PATCH_IMM64, 3}, {24, PATCH_IMM8, 2}, {31, PATCH_REX_R, 4}, {33, PATCH_MODRM_REG, 4}, {36, PATCH_IMM64, 3}, {50, PATCH_IMM8, 2}, {58, PATCH_DISP32_CTX, 1} } },
    { S_PBIT_GET,          sizeof(S_PBIT_GET),        10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_META_DISP32_HI, 3}, {10, PATCH_REX_R, 2}, {12, PATCH_MODRM_REG, 2}, {16, PATCH_META_BYTE1, 3}, {20, PATCH_META_BYTE0, 3}, {26, PATCH_IMM64, 4}, {37, PATCH_REX_B, 0}, {39, PATCH_MODRM_RM, 0} } },
    { S_PBIT_SET,          sizeof(S_PBIT_SET),        12, { {0, PATCH_REX_B, 2}, {1, PATCH_OP_ADD_REG, 2}, {2, PATCH_REX_R, 0}, {4, PATCH_MODRM_REG, 0}, {9, PATCH_META_DISP32_HI, 3}, {13, PATCH_REX_R, 1}, {15, PATCH_MODRM_REG, 1}, {19, PATCH_META_BYTE1, 3}, {23, PATCH_META_BYTE0, 3}, {26, PATCH_IMM64, 4}, {51, PATCH_IMM64, 4}, {73, PATCH_META_DISP32_HI, 3} } },
    { S_ARR_GET,           sizeof(S_ARR_GET),          6, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {7, PATCH_REX_R, 2}, {9, PATCH_MODRM_REG, 2}, {14, PATCH_REX_B, 0}, {16, PATCH_MODRM_RM, 0} } },
    { S_ARR_SET,           sizeof(S_ARR_SET),          6, { {0, PATCH_REX_B, 2}, {1, PATCH_OP_ADD_REG, 2}, {2, PATCH_REX_R, 0}, {4, PATCH_MODRM_REG, 0}, {9, PATCH_REX_R, 1}, {11, PATCH_MODRM_REG, 1} } },
    { S_LEN_ARR,           sizeof(S_LEN_ARR),          4, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_R, 0}, {5, PATCH_MODRM_REG, 0} } },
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
    { S_INPUT_I64,         sizeof(S_INPUT_I64),        3, { {10, PATCH_IMM64, 0}, {36, PATCH_REX_B, 1}, {38, PATCH_MODRM_RM, 1} } },
    { S_PRINT_I64,         sizeof(S_PRINT_I64),        3, { {8, PATCH_REX_R, 0}, {10, PATCH_MODRM_REG, 0}, {13, PATCH_IMM64, 1} } },
    { S_PRINT_STR,         sizeof(S_PRINT_STR),        2, { {10, PATCH_IMM64, 0}, {20, PATCH_IMM64, 1} } },
    { S_CALL_VOID,         sizeof(S_CALL_VOID),        1, { {10, PATCH_IMM64, 0} } },
    { S_CALL,              sizeof(S_CALL),             4, { {11, PATCH_DISP32_CTX, 0}, {17, PATCH_IMM64, 1}, {43, PATCH_REX_B, 2}, {45, PATCH_MODRM_RM, 2} } },
    { S_CALL_I64_2,        sizeof(S_CALL_I64_2),       7, { {8, PATCH_REX_R, 1}, {10, PATCH_MODRM_REG, 1}, {12, PATCH_REX_R, 2}, {14, PATCH_MODRM_REG, 2}, {18, PATCH_IMM64, 3}, {44, PATCH_REX_B, 0}, {46, PATCH_MODRM_RM, 0} } },
#else
    { S_INPUT_I64,         sizeof(S_INPUT_I64),        3, { {12, PATCH_IMM64, 0}, {32, PATCH_REX_B, 1}, {34, PATCH_MODRM_RM, 1} } },
    { S_PRINT_I64,         sizeof(S_PRINT_I64),        3, { {10, PATCH_REX_R, 0}, {12, PATCH_MODRM_REG, 0}, {15, PATCH_IMM64, 1} } },
    { S_PRINT_STR,         sizeof(S_PRINT_STR),        2, { {12, PATCH_IMM64, 0}, {22, PATCH_IMM64, 1} } },
    { S_CALL_VOID,         sizeof(S_CALL_VOID),        1, { {12, PATCH_IMM64, 0} } },
    { S_CALL,              sizeof(S_CALL),             4, { {13, PATCH_DISP32_CTX, 0}, {19, PATCH_IMM64, 1}, {47, PATCH_REX_B, 2}, {49, PATCH_MODRM_RM, 2} } },
    { S_CALL_I64_2,        sizeof(S_CALL_I64_2),       7, { {10, PATCH_REX_R, 1}, {12, PATCH_MODRM_REG, 1}, {14, PATCH_REX_R, 2}, {16, PATCH_MODRM_REG, 2}, {20, PATCH_IMM64, 3}, {40, PATCH_REX_B, 0}, {42, PATCH_MODRM_RM, 0} } },
#endif
    { S_RET_VAL,           sizeof(S_RET_VAL),          2, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0} } },
    { S_RET_VOID,          sizeof(S_RET_VOID),         0, {} },
    // 65..88
    { S_FADD_RR,           sizeof(S_FADD_RR),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {15, PATCH_REX_B, 0}, {18, PATCH_MODRM_RM, 0} } },
    { S_FSUB_RR,           sizeof(S_FSUB_RR),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {15, PATCH_REX_B, 0}, {18, PATCH_MODRM_RM, 0} } },
    { S_FMUL_RR,           sizeof(S_FMUL_RR),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {15, PATCH_REX_B, 0}, {18, PATCH_MODRM_RM, 0} } },
    { S_FDIV_RR,           sizeof(S_FDIV_RR),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {15, PATCH_REX_B, 0}, {18, PATCH_MODRM_RM, 0} } },
    { S_FNEG_R,            sizeof(S_FNEG_R),           6, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {13, PATCH_REX_B, 0}, {15, PATCH_MODRM_RM, 0} } },
    { S_FSQRT_R,           sizeof(S_FSQRT_R),          4, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {10, PATCH_REX_B, 0}, {13, PATCH_MODRM_RM, 0} } },
    { S_I2F_R,             sizeof(S_I2F_R),            4, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 0}, {9, PATCH_MODRM_RM, 0} } },
    { S_F2I_R,             sizeof(S_F2I_R),            4, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_FCMP_JE,           sizeof(S_FCMP_JE),          5, { {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_RM, 0}, {6, PATCH_REX_B, 1}, {9, PATCH_MODRM_RM, 1}, {16, PATCH_REL32_JMP, 2} } },
    { S_FCMP_JNE,          sizeof(S_FCMP_JNE),         5, { {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_RM, 0}, {6, PATCH_REX_B, 1}, {9, PATCH_MODRM_RM, 1}, {16, PATCH_REL32_JMP, 2} } },
    { S_FCMP_JB,           sizeof(S_FCMP_JB),          5, { {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_RM, 0}, {6, PATCH_REX_B, 1}, {9, PATCH_MODRM_RM, 1}, {16, PATCH_REL32_JMP, 2} } },
    { S_FCMP_JBE,          sizeof(S_FCMP_JBE),         5, { {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_RM, 0}, {6, PATCH_REX_B, 1}, {9, PATCH_MODRM_RM, 1}, {16, PATCH_REL32_JMP, 2} } },
    { S_FCMP_JA,           sizeof(S_FCMP_JA),          5, { {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_RM, 0}, {6, PATCH_REX_B, 1}, {9, PATCH_MODRM_RM, 1}, {16, PATCH_REL32_JMP, 2} } },
    { S_FCMP_JAE,          sizeof(S_FCMP_JAE),         5, { {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_RM, 0}, {6, PATCH_REX_B, 1}, {9, PATCH_MODRM_RM, 1}, {16, PATCH_REL32_JMP, 2} } },
    { S_FTEST_JZ,          sizeof(S_FTEST_JZ),         3, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {8, PATCH_REL32_JMP, 1} } },
    { S_FTEST_JNZ,         sizeof(S_FTEST_JNZ),        3, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {8, PATCH_REL32_JMP, 1} } },
    { S_FSET_EQ,           sizeof(S_FSET_EQ),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {17, PATCH_REX_R, 0}, {20, PATCH_MODRM_REG, 0} } },
    { S_FSET_NE,           sizeof(S_FSET_NE),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {17, PATCH_REX_R, 0}, {20, PATCH_MODRM_REG, 0} } },
    { S_FSET_LT,           sizeof(S_FSET_LT),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {17, PATCH_REX_R, 0}, {20, PATCH_MODRM_REG, 0} } },
    { S_FSET_LE,           sizeof(S_FSET_LE),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {17, PATCH_REX_R, 0}, {20, PATCH_MODRM_REG, 0} } },
    { S_FSET_GT,           sizeof(S_FSET_GT),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {17, PATCH_REX_R, 0}, {20, PATCH_MODRM_REG, 0} } },
    { S_FSET_GE,           sizeof(S_FSET_GE),          6, { {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_RM, 1}, {6, PATCH_REX_B, 2}, {9, PATCH_MODRM_RM, 2}, {17, PATCH_REX_R, 0}, {20, PATCH_MODRM_REG, 0} } },
    { S_STR8_GET,          sizeof(S_STR8_GET),         6, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_R, 2}, {5, PATCH_MODRM_REG, 2}, {18, PATCH_REX_B, 0}, {20, PATCH_MODRM_RM, 0} } },
#if defined(_WIN32)
    { S_CALL_I64_1,        sizeof(S_CALL_I64_1),       5, { {8, PATCH_REX_R, 1}, {10, PATCH_MODRM_REG, 1}, {13, PATCH_IMM64, 2}, {39, PATCH_REX_B, 0}, {41, PATCH_MODRM_RM, 0} } },
#else
    { S_CALL_I64_1,        sizeof(S_CALL_I64_1),       5, { {10, PATCH_REX_R, 1}, {12, PATCH_MODRM_REG, 1}, {15, PATCH_IMM64, 2}, {35, PATCH_REX_B, 0}, {37, PATCH_MODRM_RM, 0} } },
#endif
    // 89..97
    { S_ADD3_RR,                sizeof(S_ADD3_RR),                6, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 1}, {0, PATCH_REX_X, 2}, {2, PATCH_MODRM_REG, 0}, {3, PATCH_SIB_BASE, 1}, {3, PATCH_SIB_INDEX, 2} } },
    { S_DIV_CONST_U32_FAST,     sizeof(S_DIV_CONST_U32_FAST),     6, { {1, PATCH_IMM32, 3}, {5, PATCH_REX_B, 1}, {8, PATCH_MODRM_RM, 1}, {12, PATCH_IMM8, 4}, {13, PATCH_REX_B, 0}, {15, PATCH_MODRM_RM, 0} } },
    { S_MOD_CONST_U32_FAST,     sizeof(S_MOD_CONST_U32_FAST),    11, { {1, PATCH_IMM32, 3}, {5, PATCH_REX_B, 1}, {8, PATCH_MODRM_RM, 1}, {12, PATCH_IMM8, 4}, {15, PATCH_IMM32, 2}, {19, PATCH_REX_B, 0}, {19, PATCH_REX_R, 1}, {21, PATCH_MODRM_RM, 0}, {21, PATCH_MODRM_REG, 1}, {22, PATCH_REX_B, 0}, {24, PATCH_MODRM_RM, 0} } },
    { S_MOD_CONST_INPLACE_FAST, sizeof(S_MOD_CONST_INPLACE_FAST), 7, { {1, PATCH_IMM32, 2}, {5, PATCH_REX_B, 0}, {8, PATCH_MODRM_RM, 0}, {12, PATCH_IMM8, 3}, {15, PATCH_IMM32, 1}, {19, PATCH_REX_B, 0}, {21, PATCH_MODRM_RM, 0} } },
    { S_MOD_POW2_U32_FAST,      sizeof(S_MOD_POW2_U32_FAST),      7, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_B, 0}, {5, PATCH_MODRM_RM, 0}, {6, PATCH_IMM32, 2} } },
    { S_MOD_Z_JMP_FAST,         sizeof(S_MOD_Z_JMP_FAST),         5, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {8, PATCH_IMM32, 2}, {14, PATCH_REL32_JMP, 3} } },
    { S_MOD_NZ_JMP_FAST,        sizeof(S_MOD_NZ_JMP_FAST),        5, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1}, {8, PATCH_IMM32, 2}, {14, PATCH_REL32_JMP, 3} } },
    { S_PTR_ARR_GET,            sizeof(S_PTR_ARR_GET),            7, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_DISP32_CTX, 2}, {14, PATCH_REX_R, 3}, {16, PATCH_MODRM_REG, 3}, {21, PATCH_REX_B, 0}, {23, PATCH_MODRM_RM, 0} } },
    { S_PTR_ARR_SET,            sizeof(S_PTR_ARR_SET),            7, { {0, PATCH_REX_B, 3}, {1, PATCH_OP_ADD_REG, 3}, {2, PATCH_REX_R, 0}, {4, PATCH_MODRM_REG, 0}, {8, PATCH_DISP32_CTX, 1}, {16, PATCH_REX_R, 2}, {18, PATCH_MODRM_REG, 2} } },
    // 98..126
    { S_XMOV_RR,   sizeof(S_XMOV_RR),   4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XADD_RR,   sizeof(S_XADD_RR),   4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XSUB_RR,   sizeof(S_XSUB_RR),   4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XMUL_RR,   sizeof(S_XMUL_RR),   4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XDIV_RR,   sizeof(S_XDIV_RR),   4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XNEG_R,    sizeof(S_XNEG_R),    6, { {16, PATCH_REX_R, 0}, {16, PATCH_REX_B, 1}, {19, PATCH_MODRM_REG, 0}, {19, PATCH_MODRM_RM, 1}, {21, PATCH_REX_R, 0}, {24, PATCH_MODRM_REG, 0} } },
    { S_XSQRT_R,   sizeof(S_XSQRT_R),   4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XLOAD_IMM, sizeof(S_XLOAD_IMM), 3, { {2, PATCH_IMM64, 1}, {11, PATCH_REX_R, 0}, {14, PATCH_MODRM_REG, 0} } },
    { S_XLOAD_MEM, sizeof(S_XLOAD_MEM), 3, { {1, PATCH_REX_R, 0}, {4, PATCH_MODRM_REG, 0}, {5, PATCH_DISP32_CTX, 1} } },
    { S_XSTORE_MEM,sizeof(S_XSTORE_MEM),3, { {1, PATCH_REX_R, 1}, {4, PATCH_MODRM_REG, 1}, {5, PATCH_DISP32_CTX, 0} } },
    { S_XI2F_R,    sizeof(S_XI2F_R),    4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XF2I_R,    sizeof(S_XF2I_R),    4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_X2GP,      sizeof(S_X2GP),      4, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 0}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 0} } },
    { S_GP2X,      sizeof(S_GP2X),      4, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1} } },
    { S_XCMP_JE,   sizeof(S_XCMP_JE),   5, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1}, {7, PATCH_REL32_JMP, 2} } },
    { S_XCMP_JNE,  sizeof(S_XCMP_JNE),  5, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1}, {7, PATCH_REL32_JMP, 2} } },
    { S_XCMP_JB,   sizeof(S_XCMP_JB),   5, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1}, {7, PATCH_REL32_JMP, 2} } },
    { S_XCMP_JBE,  sizeof(S_XCMP_JBE),  5, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1}, {7, PATCH_REL32_JMP, 2} } },
    { S_XCMP_JA,   sizeof(S_XCMP_JA),   5, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1}, {7, PATCH_REL32_JMP, 2} } },
    { S_XCMP_JAE,  sizeof(S_XCMP_JAE),  5, { {1, PATCH_REX_R, 0}, {1, PATCH_REX_B, 1}, {4, PATCH_MODRM_REG, 0}, {4, PATCH_MODRM_RM, 1}, {7, PATCH_REL32_JMP, 2} } },
    { S_XTEST_JZ,  sizeof(S_XTEST_JZ),  3, { {5, PATCH_REX_B, 0}, {8, PATCH_MODRM_RM, 0}, {11, PATCH_REL32_JMP, 1} } },
    { S_XTEST_JNZ, sizeof(S_XTEST_JNZ), 3, { {5, PATCH_REX_B, 0}, {8, PATCH_MODRM_RM, 0}, {11, PATCH_REL32_JMP, 1} } },
    { S_XSET_EQ,   sizeof(S_XSET_EQ),   6, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 2}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 2}, {8, PATCH_REX_R, 0}, {11, PATCH_MODRM_REG, 0} } },
    { S_XSET_NE,   sizeof(S_XSET_NE),   6, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 2}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 2}, {8, PATCH_REX_R, 0}, {11, PATCH_MODRM_REG, 0} } },
    { S_XSET_LT,   sizeof(S_XSET_LT),   6, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 2}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 2}, {8, PATCH_REX_R, 0}, {11, PATCH_MODRM_REG, 0} } },
    { S_XSET_LE,   sizeof(S_XSET_LE),   6, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 2}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 2}, {8, PATCH_REX_R, 0}, {11, PATCH_MODRM_REG, 0} } },
    { S_XSET_GT,   sizeof(S_XSET_GT),   6, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 2}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 2}, {8, PATCH_REX_R, 0}, {11, PATCH_MODRM_REG, 0} } },
    { S_XSET_GE,   sizeof(S_XSET_GE),   6, { {1, PATCH_REX_R, 1}, {1, PATCH_REX_B, 2}, {4, PATCH_MODRM_REG, 1}, {4, PATCH_MODRM_RM, 2}, {8, PATCH_REX_R, 0}, {11, PATCH_MODRM_REG, 0} } },
    { S_XRET_VAL,  sizeof(S_XRET_VAL),  2, { {1, PATCH_REX_R, 0}, {4, PATCH_MODRM_REG, 0} } },
#if defined(_WIN32)
    { S_CALL_I64_3, sizeof(S_CALL_I64_3), 9, { {8, PATCH_REX_B, 1}, {9, PATCH_OP_ADD_REG, 1}, {10, PATCH_REX_B, 2}, {11, PATCH_OP_ADD_REG, 2}, {12, PATCH_REX_B, 3}, {13, PATCH_OP_ADD_REG, 3}, {20, PATCH_IMM64, 4}, {46, PATCH_REX_B, 0}, {48, PATCH_MODRM_RM, 0} } },
#else
    { S_CALL_I64_3, sizeof(S_CALL_I64_3), 9, { {10, PATCH_REX_B, 1}, {11, PATCH_OP_ADD_REG, 1}, {12, PATCH_REX_B, 2}, {13, PATCH_OP_ADD_REG, 2}, {14, PATCH_REX_B, 3}, {15, PATCH_OP_ADD_REG, 3}, {21, PATCH_IMM64, 4}, {41, PATCH_REX_B, 0}, {43, PATCH_MODRM_RM, 0} } },
#endif
    { S_ARR_GET_CHK, sizeof(S_ARR_GET_CHK), 6, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_R, 2}, {5, PATCH_MODRM_REG, 2}, {23, PATCH_REX_B, 0}, {25, PATCH_MODRM_RM, 0} } },
    { S_ARR_SET_CHK, sizeof(S_ARR_SET_CHK), 6, { {0, PATCH_REX_B, 2}, {1, PATCH_OP_ADD_REG, 2}, {2, PATCH_REX_R, 0}, {4, PATCH_MODRM_REG, 0}, {5, PATCH_REX_R, 1}, {7, PATCH_MODRM_REG, 1} } }
};

} // namespace Geemeth