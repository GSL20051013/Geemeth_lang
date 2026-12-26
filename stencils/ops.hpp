#pragma once
#include "asm.hpp"

namespace Geemeth {

enum Opcode : uint8_t {
    OP_NONE = 0,
    OP_LOAD_IMM32_R, OP_LOAD_IMM_R, OP_MOV_RR, OP_ADD_RR, OP_SUB_RR, OP_ADD_RI8, OP_ADD_RI32,
    OP_MUL_RR, OP_MUL_RI32, OP_DIV_RR, OP_MOD_RR,
    OP_DIV_CONST_U32, OP_MOD_CONST_U32, OP_MOD_CONST_INPLACE, OP_MOD_POW2_U32,
    OP_MOD_Z_JMP, OP_MOD_NZ_JMP, OP_TEST_MASK_JZ, OP_TEST_MASK_JNZ, OP_NEG_R,
    OP_LOAD_MEM, OP_STORE_MEM, OP_ADD_MEM_I8, OP_LEA_FRAME, OP_LOAD_PTR_OFF, OP_STORE_PTR_OFF,
    OP_GET_BIT_CONST, OP_SET_BIT_CONST, OP_PBIT_GET, OP_PBIT_SET,
    OP_ARR_GET, OP_ARR_SET, OP_LEN_ARR,
    OP_CMP_JE, OP_CMP_JNE, OP_CMP_JL, OP_CMP_JLE, OP_CMP_JG, OP_CMP_JGE,
    OP_CMP_RI_JE, OP_CMP_RI_JNE, OP_CMP_RI_JL, OP_CMP_RI_JLE, OP_CMP_RI_JG, OP_CMP_RI_JGE,
    OP_TEST_JZ, OP_TEST_JNZ,
    OP_SET_EQ, OP_SET_NE, OP_SET_LT, OP_SET_LE, OP_SET_GT, OP_SET_GE, OP_NOT_R, OP_JMP,
    OP_INPUT_I64, OP_PRINT_I64, OP_PRINT_STR, OP_CALL_VOID, OP_CALL, OP_CALL_I64_2, OP_RET_VAL, OP_RET_VOID,
    OP_FTEST_JZ, OP_FTEST_JNZ,
    OP_STR8_GET, OP_CALL_I64_1, OP_ADD3_RR,
    OP_DIV_CONST_U32_FAST, OP_MOD_CONST_U32_FAST, OP_MOD_CONST_INPLACE_FAST,
    OP_MOD_POW2_U32_FAST, OP_MOD_Z_JMP_FAST, OP_MOD_NZ_JMP_FAST,
    OP_PTR_ARR_GET, OP_PTR_ARR_SET,
    OP_XMOV_RR, OP_XADD_RR, OP_XSUB_RR, OP_XMUL_RR, OP_XDIV_RR, OP_XNEG_R, OP_XSQRT_R,
    OP_XLOAD_IMM, OP_XLOAD_MEM, OP_XSTORE_MEM, OP_XI2F_R, OP_XF2I_R, OP_X2GP, OP_GP2X,
    OP_XCMP_JE, OP_XCMP_JNE, OP_XCMP_JB, OP_XCMP_JBE, OP_XCMP_JA, OP_XCMP_JAE,
    OP_XTEST_JZ, OP_XTEST_JNZ,
    OP_XSET_EQ, OP_XSET_NE, OP_XSET_LT, OP_XSET_LE, OP_XSET_GT, OP_XSET_GE, OP_XRET_VAL,
    OP_CALL_I64_3, OP_CALL_F64_1, OP_CALL_F64_2,
    OP_ARR_GET_CHK, OP_ARR_SET_CHK,
    OP_AND_RR, OP_OR_RR, OP_XOR_RR, OP_AND_RI32, OP_OR_RI32, OP_XOR_RI32,
    OP_BNOT_R, OP_SHL_RR, OP_SAR_RR, OP_SHL_RI8, OP_SAR_RI8,
    OP_XARR_GET, OP_XARR_SET, OP_CALL_R1, OP_CALL_SELF_R1, OP_CALL_SELF_R1_0
};

namespace StencilEnc {

consteval StencilEntry rr(uint8_t op) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 0).rel(rx, PATCH_REX_R, 1).db(op);
    uint8_t mr = s.e.length; return s.db(0xC0).rel(mr, PATCH_MODRM_RM, 0).rel(mr, PATCH_MODRM_REG, 1).done();
}
consteval StencilEntry ri32(uint8_t mr_base) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 0).db(0x81);
    uint8_t mr = s.e.length; return s.db(mr_base).rel(mr, PATCH_MODRM_RM, 0).imm32_op(1).done();
}
consteval StencilEntry sh_rr(uint8_t mr_base) {
    SB s; s.mov_to_reg(1, 1); uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 0).db(0xD3);
    uint8_t mr = s.e.length; return s.db(mr_base).rel(mr, PATCH_MODRM_RM, 0).done();
}
consteval StencilEntry sh_ri8(uint8_t mr_base) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 0).db(0xC1);
    uint8_t mr = s.e.length; return s.db(mr_base).rel(mr, PATCH_MODRM_RM, 0).imm8_op(1).done();
}
consteval StencilEntry un_r(uint8_t mr_base) {
    SB s; s.mov_to_rax(1); s.db(0x48).db(0xF7).db(mr_base); return s.mov_from_rax(0).done();
}
consteval StencilEntry cmp_jcc(uint8_t cc) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 0).rel(rx, PATCH_REX_R, 1).db(0x39);
    uint8_t mr = s.e.length; s.db(0xC0).rel(mr, PATCH_MODRM_RM, 0).rel(mr, PATCH_MODRM_REG, 1);
    return s.db(0x0F).db(cc).jmp_rel32(2).done();
}
consteval StencilEntry cmp_ri_jcc(uint8_t cc) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 0).db(0x81);
    uint8_t mr = s.e.length; s.db(0xF8).rel(mr, PATCH_MODRM_RM, 0).imm32_op(1);
    return s.db(0x0F).db(cc).jmp_rel32(2).done();
}
consteval StencilEntry set_cc(uint8_t cc) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_B, 1).rel(rx, PATCH_REX_R, 2).db(0x39);
    uint8_t mr = s.e.length; s.db(0xC0).rel(mr, PATCH_MODRM_RM, 1).rel(mr, PATCH_MODRM_REG, 2);
    s.db(0x0F).db(cc).db(0xC0);
    uint8_t rx2 = s.e.length; s.db(0x48).rel(rx2, PATCH_REX_R, 0).db(0x0F).db(0xB6);
    uint8_t mr2 = s.e.length; return s.db(0xC0).rel(mr2, PATCH_MODRM_REG, 0).done();
}
consteval StencilEntry test_jcc(uint8_t cc) {
    SB s; uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_R, 0).rel(rx, PATCH_REX_B, 0).db(0x85);
    uint8_t mr = s.e.length; s.db(0xC0).rel(mr, PATCH_MODRM_REG, 0).rel(mr, PATCH_MODRM_RM, 0);
    return s.db(0x0F).db(cc).jmp_rel32(1).done();
}
consteval StencilEntry xrr(uint8_t pre, uint8_t op) {
    SB s; s.flag(SF_XMM).db(pre); uint8_t rx = s.e.length;
    s.db(0x40).rel(rx, PATCH_REX_R, 0).rel(rx, PATCH_REX_B, 1).db(0x0F).db(op);
    uint8_t mr = s.e.length; return s.db(0xC0).rel(mr, PATCH_MODRM_REG, 0).rel(mr, PATCH_MODRM_RM, 1).done();
}
consteval StencilEntry xcmp_jcc(uint8_t cc) {
    SB s; s.flag(SF_XMM).db(0x66); uint8_t rx = s.e.length;
    s.db(0x40).rel(rx, PATCH_REX_R, 0).rel(rx, PATCH_REX_B, 1).db(0x0F).db(0x2E);
    uint8_t mr = s.e.length; s.db(0xC0).rel(mr, PATCH_MODRM_REG, 0).rel(mr, PATCH_MODRM_RM, 1);
    return s.db(0x0F).db(cc).jmp_rel32(2).done();
}
consteval StencilEntry xset_cc(uint8_t cc) {
    SB s; s.flag(SF_XMM).db(0x66); uint8_t rx = s.e.length;
    s.db(0x40).rel(rx, PATCH_REX_R, 1).rel(rx, PATCH_REX_B, 2).db(0x0F).db(0x2E);
    uint8_t mr = s.e.length; s.db(0xC0).rel(mr, PATCH_MODRM_REG, 1).rel(mr, PATCH_MODRM_RM, 2).db(0x0F).db(cc).db(0xC0);
    uint8_t rx2 = s.e.length; s.db(0x48).rel(rx2, PATCH_REX_R, 0).db(0x0F).db(0xB6);
    uint8_t mr2 = s.e.length; return s.db(0xC0).rel(mr2, PATCH_MODRM_REG, 0).done();
}
consteval StencilEntry divmod_rr(bool is_mod) {
    SB s; s.flag(SF_CALLS | SF_DIV0_CHK);
    uint8_t rx = s.e.length; s.db(0x48).rel(rx, PATCH_REX_R, 2).rel(rx, PATCH_REX_B, 2).db(0x85);
    uint8_t mr = s.e.length; s.db(0xC0).rel(mr, PATCH_MODRM_REG, 2).rel(mr, PATCH_MODRM_RM, 2);
    s.db(0x0F).db(0x84); s.e.stub_patch_off = s.e.length; s.dw32(0);
    s.mov_to_rax(1).mov_to_rdx(1);
    uint8_t rx2 = s.e.length; s.db(0x48).rel(rx2, PATCH_REX_R, 2).db(0x09);
    uint8_t mr2 = s.e.length; s.db(0xC2).rel(mr2, PATCH_MODRM_REG, 2);
    s.db(0x48).db(0xC1).db(0xEA).db(0x20).db(0x75).db(0x07).db(0x31).db(0xD2);
    uint8_t rx3 = s.e.length; s.db(0x40).rel(rx3, PATCH_REX_B, 2).db(0xF7);
    uint8_t mr3 = s.e.length; s.db(0xF0).rel(mr3, PATCH_MODRM_RM, 2).db(0xEB).db(0x05).db(0x48).db(0x99);
    uint8_t rx4 = s.e.length; s.db(0x48).rel(rx4, PATCH_REX_B, 2).db(0xF7);
    uint8_t mr4 = s.e.length; s.db(0xF8).rel(mr4, PATCH_MODRM_RM, 2);
    s.e.stub_resume_off = s.e.length;
    if (is_mod) s.mov_from_rdx(0); else s.mov_from_rax(0);
    return s.done();
}
consteval StencilEntry call_jit(bool has_r1, bool is_self, bool no_save) {
    SB s; s.flag(SF_CALLS);
    if (!no_save) s.save_gp();
    if (has_r1) s.mov_to_rdx(3);
    s.lea_rbx_disp(ABI_ARG0, 0);
    if (is_self) s.db(0xE8).self_rel32(1);
    else {
        uint8_t spin = s.e.length;
        s.mov_imm64_reg(0, 1);
        s.db(0x48).db(0x8B).db(0x00) // mov rax, [rax]
         .db(0x48).db(0x85).db(0xC0) // test rax, rax
         .db(0x75).db(0x04)          // jnz +4 (fast path straight to call)
         .db(0xF3).db(0x90)          // pause
         .db(0xEB);
        uint8_t jb = s.e.length; s.db(0);
        s.e.bytes[jb] = static_cast<uint8_t>(spin - (jb + 1));
        s.db(0xFF).db(0xD0);         // call rax
    }
    if (!no_save) s.restore_gp();
    return s.mov_from_rax(2).done();
}
consteval StencilEntry call_i64(int arity) {
    SB s; s.flag(SF_CALLS); s.call_prep(0);
    if (arity == 1)      { s.mov_to_reg(ABI_ARG0, 1); s.mov_imm64_reg(0, 2); }
    else if (arity == 2) { s.mov_to_rax(1).db(0x50).mov_to_reg(ABI_ARG1, 2).pop_reg(ABI_ARG0).mov_imm64_reg(0, 3); }
    else if (arity == 3) { s.push_op(1).push_op(2).push_op(3).pop_reg(ABI_ARG2).pop_reg(ABI_ARG1).pop_reg(ABI_ARG0).mov_imm64_reg(0, 4); }
    else                 { s.mov_imm64_reg(0, 0); }
    s.db(0xFF).db(0xD0).call_done(0);
    return s.mov_from_rax(arity == 0 ? 1 : 0).done();
}
consteval StencilEntry call_f64(int arity) {
    SB s; s.flag(SF_CALLS | SF_XMM);
    constexpr uint8_t XCNT = ABI_WIN64 ? 3 : 13;
    constexpr uint8_t XBYTES = XCNT * 16;
    s.save_gp();
    if constexpr (ABI_WIN64) s.sub_rsp(0x20 + XBYTES); else s.sub_rsp32(XBYTES);
    for (uint8_t i = 0; i < XCNT; ++i) s.xmm_mem(0x7F, static_cast<uint8_t>(3 + i), (ABI_WIN64 ? 0x20 : 0) + i * 16);
    if (arity == 1) { s.movsd_to_xmm(0, 1); s.mov_imm64_reg(0, 2); }
    else            { s.movsd_to_xmm(2, 2).movsd_to_xmm(0, 1).movsd_fix(1, 2).mov_imm64_reg(0, 3); }
    s.db(0xFF).db(0xD0);
    for (uint8_t i = 0; i < XCNT; ++i) s.xmm_mem(0x6F, static_cast<uint8_t>(3 + i), (ABI_WIN64 ? 0x20 : 0) + i * 16);
    if constexpr (ABI_WIN64) s.add_rsp(0x20 + XBYTES); else s.add_rsp32(XBYTES);
    s.restore_gp();
    return s.movsd_from_xmm(0, 0).done();
}
consteval StencilEntry arr_get(bool chk, bool is_xmm) {
    SB s; if (chk) s.flag(SF_CALLS | SF_OOB_GET); if (is_xmm) s.flag(SF_XMM);
    s.mov_to_rax(1);
    if (chk) { s.mov_to_rdx(2).db(0x48).db(0x3B).db(0x10).db(0x0F).db(0x83); s.e.stub_patch_off = s.e.length; s.dw32(0); }
    s.db(0x48).db(0x8B).db(0x40).db(0x10);
    if (!chk) s.mov_to_rdx(2);
    if (is_xmm) {
        s.db(0xF2); uint8_t rx = s.e.length; s.db(0x40).rel(rx, PATCH_REX_R, 0).db(0x0F).db(0x10);
        uint8_t mr = s.e.length; return s.db(0x04).rel(mr, PATCH_MODRM_REG, 0).db(0xD0).done();
    }
    s.db(0x48).db(0x8B).db(0x04).db(0xD0);
    if (chk) s.e.stub_resume_off = s.e.length;
    return s.mov_from_rax(0).done();
}
consteval StencilEntry arr_set(bool chk, bool is_xmm) {
    SB s; if (chk) s.flag(SF_CALLS | SF_OOB_SET); if (is_xmm) s.flag(SF_XMM);
    if (!is_xmm) s.push_op(2);
    s.mov_to_rax(0);
    if (chk) { s.mov_to_rdx(1).db(0x48).db(0x3B).db(0x10).db(0x0F).db(0x83); s.e.stub_patch_off = s.e.length; s.dw32(0); }
    s.db(0x48).db(0x8B).db(0x40).db(0x10);
    if (!chk) s.mov_to_rdx(1);
    if (is_xmm) {
        s.db(0xF2); uint8_t rx = s.e.length; s.db(0x40).rel(rx, PATCH_REX_R, 2).db(0x0F).db(0x11);
        uint8_t mr = s.e.length; return s.db(0x04).rel(mr, PATCH_MODRM_REG, 2).db(0xD0).done();
    }
    s.db(0x59).db(0x48).db(0x89).db(0x0C).db(0xD0);
    if (chk) s.e.stub_resume_off = s.e.length;
    return s.done();
}

consteval auto build_stencil_table() {
    struct T { StencilEntry e[256]{}; } t;
    auto set = [&](Opcode op, StencilEntry s) { t.e[op] = s; };
    auto patch_rel8 = [](SB& s, uint8_t disp_off) { s.e.bytes[disp_off] = static_cast<uint8_t>(s.e.length - disp_off - 1); };

    { SB s; uint8_t r=s.e.length; s.db(0x40).rel(r,PATCH_REX_B,0); uint8_t o=s.e.length; s.db(0xB8).rel(o,PATCH_OP_ADD_REG,0).imm32_op(1); set(OP_LOAD_IMM32_R, s.done()); }
    { SB s; uint8_t r=s.e.length; s.db(0x48).rel(r,PATCH_REX_B,0); uint8_t o=s.e.length; s.db(0xB8).rel(o,PATCH_OP_ADD_REG,0).imm64_op(1); set(OP_LOAD_IMM_R, s.done()); }
    set(OP_MOV_RR, rr(0x89)); set(OP_ADD_RR, rr(0x01)); set(OP_SUB_RR, rr(0x29));
    set(OP_AND_RR, rr(0x21)); set(OP_OR_RR,  rr(0x09)); set(OP_XOR_RR, rr(0x31));
    set(OP_ADD_RI32, ri32(0xC0)); set(OP_AND_RI32, ri32(0xE0)); set(OP_OR_RI32, ri32(0xC8)); set(OP_XOR_RI32, ri32(0xF0));
    set(OP_SHL_RR, sh_rr(0xE0)); set(OP_SAR_RR, sh_rr(0xF8)); set(OP_SHL_RI8, sh_ri8(0xE0)); set(OP_SAR_RI8, sh_ri8(0xF8));
    set(OP_NEG_R, un_r(0xD8)); set(OP_BNOT_R, un_r(0xD0));
    { SB s; uint8_t r=s.e.length; s.db(0x48).rel(r,PATCH_REX_B,0).db(0x83); uint8_t m=s.e.length; s.db(0xC0).rel(m,PATCH_MODRM_RM,0).imm8_op(1); set(OP_ADD_RI8, s.done()); }
    { SB s; uint8_t r=s.e.length; s.db(0x48).rel(r,PATCH_REX_R,0).rel(r,PATCH_REX_B,1).db(0x0F).db(0xAF); uint8_t m=s.e.length; s.db(0xC0).rel(m,PATCH_MODRM_REG,0).rel(m,PATCH_MODRM_RM,1); set(OP_MUL_RR, s.done()); }
    { SB s; uint8_t r=s.e.length; s.db(0x48).rel(r,PATCH_REX_R,0).rel(r,PATCH_REX_B,1).db(0x69); uint8_t m=s.e.length; s.db(0xC0).rel(m,PATCH_MODRM_REG,0).rel(m,PATCH_MODRM_RM,1).imm32_op(2); set(OP_MUL_RI32, s.done()); }
    { SB s; uint8_t r=s.e.length; s.db(0x48).rel(r,PATCH_REX_R,0).rel(r,PATCH_REX_B,1).rel(r,PATCH_REX_X,2).db(0x8D); uint8_t m=s.e.length; s.db(0x44).rel(m,PATCH_MODRM_REG,0); uint8_t sib=s.e.length; s.db(0x00).rel(sib,PATCH_SIB_BASE,1).rel(sib,PATCH_SIB_INDEX,2).db(0x00); set(OP_ADD3_RR, s.done()); }

    set(OP_DIV_RR, divmod_rr(false)); set(OP_MOD_RR, divmod_rr(true));

    auto emit_div_c = [&](bool fast) {
        SB s; uint8_t j1 = 0;
        if (!fast) { s.mov_to_rdx(1).db(0x48).db(0xC1).db(0xEA).db(0x1F).db(0x75); j1 = s.e.length; s.db(0); }
        s.db(0xB8).imm32_op(3);
        uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_B,1).db(0x0F).db(0xAF); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,1);
        s.db(0x48).db(0xC1).db(0xE8).imm8_op(4).mov_from_rax(0);
        if (!fast) {
            s.db(0xEB); uint8_t j2 = s.e.length; s.db(0);
            patch_rel8(s, j1);
            s.mov_to_rax(1).db(0x48).db(0xC7).db(0xC1).imm32_op(2).db(0x48).db(0x99).db(0x48).db(0xF7).db(0xF9);
            s.db(0x48).db(0x85).db(0xD2).db(0x79).db(0x03).db(0x48).db(0xFF).db(0xC8).mov_from_rax(0);
            patch_rel8(s, j2);
        }
        return s.done();
    };
    auto emit_mod_c = [&](bool inplace, bool fast) {
        SB s; uint8_t rop = inplace ? 0 : 1, j1 = 0;
        if (!fast) { s.mov_to_rdx(rop).db(0x48).db(0xC1).db(0xEA).db(0x1F).db(0x75); j1 = s.e.length; s.db(0); }
        s.db(0xB8).imm32_op(inplace ? 2 : 3);
        uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_B,rop).db(0x0F).db(0xAF); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,rop);
        s.db(0x48).db(0xC1).db(0xE8).imm8_op(inplace ? 3 : 4).db(0x69).db(0xC0).imm32_op(inplace ? 1 : 2);
        if (!inplace) {
            uint8_t rx2=s.e.length; s.db(0x48).rel(rx2,PATCH_REX_B,0).rel(rx2,PATCH_REX_R,1).db(0x89); uint8_t mr2=s.e.length; s.db(0xC0).rel(mr2,PATCH_MODRM_RM,0).rel(mr2,PATCH_MODRM_REG,1);
        }
        uint8_t rx3=s.e.length; s.db(0x48).rel(rx3,PATCH_REX_B,0).db(0x29); uint8_t mr3=s.e.length; s.db(0xC0).rel(mr3,PATCH_MODRM_RM,0);
        if (!fast) {
            s.db(0xEB); uint8_t j2 = s.e.length; s.db(0);
            patch_rel8(s, j1);
            s.mov_to_rax(rop).db(0x48).db(0xC7).db(0xC1).imm32_op(inplace ? 1 : 2);
            s.db(0x48).db(0x99).db(0x48).db(0xF7).db(0xF9).db(0x48).db(0x85).db(0xD2).db(0x79).db(0x03).db(0x48).db(0x01).db(0xCA);
            s.mov_from_rdx(0);
            patch_rel8(s, j2);
        }
        return s.done();
    };
    set(OP_DIV_CONST_U32, emit_div_c(false));       set(OP_DIV_CONST_U32_FAST, emit_div_c(true));
    set(OP_MOD_CONST_U32, emit_mod_c(false,false)); set(OP_MOD_CONST_U32_FAST, emit_mod_c(false,true));
    set(OP_MOD_CONST_INPLACE, emit_mod_c(true,false)); set(OP_MOD_CONST_INPLACE_FAST, emit_mod_c(true,true));

    auto emit_mod_pow2 = [&](bool fast) {
        SB s; uint8_t j1 = 0;
        if (!fast) { s.mov_to_rdx(1).db(0x48).db(0xC1).db(0xEA).db(0x3F).db(0x75); j1 = s.e.length; s.db(0); }
        uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_B,0).rel(rx,PATCH_REX_R,1).db(0x89); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,0).rel(mr,PATCH_MODRM_REG,1);
        uint8_t rx2=s.e.length; s.db(0x48).rel(rx2,PATCH_REX_B,0).db(0x81); uint8_t mr2=s.e.length; s.db(0xE0).rel(mr2,PATCH_MODRM_RM,0).imm32_op(2);
        if (!fast) {
            s.db(0xEB); uint8_t j2 = s.e.length; s.db(0);
            patch_rel8(s, j1);
            s.mov_to_rax(1).db(0x48).db(0xC7).db(0xC1).imm32_op(3).db(0x48).db(0x99).db(0x48).db(0xF7).db(0xF9);
            s.db(0x48).db(0x85).db(0xD2).db(0x79).db(0x03).db(0x48).db(0x01).db(0xCA).mov_from_rdx(0);
            patch_rel8(s, j2);
        }
        return s.done();
    };
    set(OP_MOD_POW2_U32, emit_mod_pow2(false)); set(OP_MOD_POW2_U32_FAST, emit_mod_pow2(true));

    auto emit_mod_jmp = [&](uint8_t cc_f, uint8_t cc_s, bool fast) {
        SB s; uint8_t j1 = 0;
        if (!fast) { s.mov_to_rdx(0).db(0x48).db(0xC1).db(0xEA).db(0x20).db(0x75); j1 = s.e.length; s.db(0); }
        uint8_t rx=s.e.length; s.db(0x40).rel(rx,PATCH_REX_B,0).db(0x69); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,0);
        s.imm32_op(fast ? 1 : 2).db(0x3D).imm32_op(fast ? 2 : 3).db(0x0F).db(cc_f).jmp_rel32(fast ? 3 : 4);
        if (!fast) {
            s.db(0xEB); uint8_t j2 = s.e.length; s.db(0);
            patch_rel8(s, j1);
            s.mov_to_rax(0).db(0x48).db(0xC7).db(0xC1).imm32_op(1).db(0x48).db(0x99).db(0x48).db(0xF7).db(0xF9);
            s.db(0x48).db(0x85).db(0xD2).db(0x0F).db(cc_s).jmp_rel32(4);
            patch_rel8(s, j2);
        }
        return s.done();
    };
    set(OP_MOD_Z_JMP, emit_mod_jmp(0x86,0x84,false)); set(OP_MOD_Z_JMP_FAST, emit_mod_jmp(0x86,0x84,true));
    set(OP_MOD_NZ_JMP,emit_mod_jmp(0x87,0x85,false)); set(OP_MOD_NZ_JMP_FAST,emit_mod_jmp(0x87,0x85,true));

    auto emit_mask_jmp = [&](uint8_t cc) {
        SB s; uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_B,0).db(0xF7); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,0);
        return s.imm32_op(1).db(0x0F).db(cc).jmp_rel32(2).done();
    };
    set(OP_TEST_MASK_JZ, emit_mask_jmp(0x84)); set(OP_TEST_MASK_JNZ, emit_mask_jmp(0x85));

    // Memory / frame / object / bitfields
    { SB s; uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,0).db(0x8B); uint8_t mr=s.e.length; s.db(0x83).rel(mr,PATCH_MODRM_REG,0).disp_ctx(1); set(OP_LOAD_MEM, s.done()); }
    { SB s; uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,1).db(0x89); uint8_t mr=s.e.length; s.db(0x83).rel(mr,PATCH_MODRM_REG,1).disp_ctx(0); set(OP_STORE_MEM, s.done()); }
    { SB s; s.db(0x48).db(0x83).db(0x83).disp_ctx(0).imm8_op(1); set(OP_ADD_MEM_I8, s.done()); }
    { SB s; uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,0).db(0x8D); uint8_t mr=s.e.length; s.db(0x83).rel(mr,PATCH_MODRM_REG,0).disp_ctx(1); set(OP_LEA_FRAME, s.done()); }
    { SB s; s.mov_to_rdx(1); uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,0).db(0x8B); uint8_t mr=s.e.length; s.db(0x82).rel(mr,PATCH_MODRM_REG,0).disp_ctx(2); set(OP_LOAD_PTR_OFF, s.done()); }
    { SB s; s.mov_to_rdx(0); uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,2).db(0x89); uint8_t mr=s.e.length; s.db(0x82).rel(mr,PATCH_MODRM_REG,2).disp_ctx(1); set(OP_STORE_PTR_OFF, s.done()); }
    { SB s; s.mov_to_rdx(1).db(0x48).db(0x8B).db(0x82).disp_ctx(2).db(0x48).db(0xC1).db(0xE8).imm8_op(3).db(0x48).db(0xBA).imm64_op(4).db(0x48).db(0x21).db(0xD0).mov_from_rax(0); set(OP_GET_BIT_CONST, s.done()); }
    { SB s; s.mov_to_rdx(0).db(0x52).db(0x48).db(0x8B).db(0x82).disp_ctx(1).db(0x48).db(0xBA).imm64_op(3).db(0x48).db(0xC1).db(0xE2).imm8_op(2).db(0x48).db(0xF7).db(0xD2).db(0x48).db(0x21).db(0xD0).db(0x48).db(0x89).db(0xC2);
      s.mov_to_reg(1, 4).db(0x48).db(0xB8).imm64_op(3).db(0x48).db(0x21).db(0xC1).db(0x48).db(0x89).db(0xD0).db(0x48).db(0x89).db(0xCA);
      s.db(0x48).db(0xC1).db(0xE2).imm8_op(2).db(0x48).db(0x09).db(0xD0).db(0x5A).db(0x48).db(0x89).db(0x82).disp_ctx(1); set(OP_SET_BIT_CONST, s.done()); }
    { SB s; s.mov_to_rdx(1).db(0x48).db(0x8B).db(0x82).rel(s.e.length,PATCH_META_DISP32_HI,3).dw32(0).mov_to_reg(1,2);
      s.db(0x48).db(0x6B).db(0xC9).rel(s.e.length,PATCH_META_BYTE1,3).db(0).db(0x48).db(0x83).db(0xC1).rel(s.e.length,PATCH_META_BYTE0,3).db(0);
      s.db(0x48).db(0xD3).db(0xE8).db(0x48).db(0xBA).imm64_op(4).db(0x48).db(0x21).db(0xD0).mov_from_rax(0); set(OP_PBIT_GET, s.done()); }
    { SB s; s.push_op(2).mov_to_rdx(0).db(0x52).db(0x48).db(0x8B).db(0x82).rel(s.e.length,PATCH_META_DISP32_HI,3).dw32(0).mov_to_reg(1,1);
      s.db(0x48).db(0x6B).db(0xC9).rel(s.e.length,PATCH_META_BYTE1,3).db(0).db(0x48).db(0x83).db(0xC1).rel(s.e.length,PATCH_META_BYTE0,3).db(0);
      s.db(0x48).db(0xBA).imm64_op(4).db(0x48).db(0xD3).db(0xE2).db(0x48).db(0xF7).db(0xD2).db(0x48).db(0x21).db(0xD0).db(0x50);
      s.db(0x48).db(0x8B).db(0x54).db(0x24).db(0x10).db(0x48).db(0xB8).imm64_op(4).db(0x48).db(0x21).db(0xC2).db(0x48).db(0xD3).db(0xE2);
      s.db(0x58).db(0x48).db(0x09).db(0xD0).db(0x5A).db(0x48).db(0x89).db(0x82).rel(s.e.length,PATCH_META_DISP32_HI,3).dw32(0).add_rsp(8);
      set(OP_PBIT_SET, s.done()); }

    set(OP_ARR_GET, arr_get(false, false)); set(OP_ARR_GET_CHK, arr_get(true, false));
    set(OP_ARR_SET, arr_set(false, false)); set(OP_ARR_SET_CHK, arr_set(true, false));
    set(OP_XARR_GET, arr_get(false, true)); set(OP_XARR_SET, arr_set(false, true));
    { SB s; s.mov_to_rdx(1).db(0x48).db(0x8B).db(0x82).disp_ctx(2).db(0x48).db(0x8B).db(0x40).db(0x10).mov_to_rdx(3).db(0x48).db(0x8B).db(0x04).db(0xD0).mov_from_rax(0); set(OP_PTR_ARR_GET, s.done()); }
    { SB s; s.push_op(3).mov_to_rdx(0).db(0x48).db(0x8B).db(0x82).disp_ctx(1).db(0x48).db(0x8B).db(0x40).db(0x10).mov_to_rdx(2).db(0x59).db(0x48).db(0x89).db(0x0C).db(0xD0); set(OP_PTR_ARR_SET, s.done()); }
    { SB s; s.mov_to_rdx(1); uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,0).db(0x8B); uint8_t mr=s.e.length; s.db(0x02).rel(mr,PATCH_MODRM_REG,0); set(OP_LEN_ARR, s.done()); }
    { SB s; s.mov_to_rax(1).mov_to_reg(1,2).db(0x48).db(0xC1).db(0xE1).db(0x03).db(0x48).db(0xD3).db(0xE8).db(0x25).dw32(0xFF).mov_from_rax(0); set(OP_STR8_GET, s.done()); }

    set(OP_CMP_JE, cmp_jcc(0x84)); set(OP_CMP_JNE, cmp_jcc(0x85)); set(OP_CMP_JL, cmp_jcc(0x8C));
    set(OP_CMP_JLE,cmp_jcc(0x8E)); set(OP_CMP_JG,  cmp_jcc(0x8F)); set(OP_CMP_JGE,cmp_jcc(0x8D));
    set(OP_CMP_RI_JE, cmp_ri_jcc(0x84)); set(OP_CMP_RI_JNE, cmp_ri_jcc(0x85)); set(OP_CMP_RI_JL, cmp_ri_jcc(0x8C));
    set(OP_CMP_RI_JLE,cmp_ri_jcc(0x8E)); set(OP_CMP_RI_JG,  cmp_ri_jcc(0x8F)); set(OP_CMP_RI_JGE,cmp_ri_jcc(0x8D));
    set(OP_TEST_JZ, test_jcc(0x84)); set(OP_TEST_JNZ, test_jcc(0x85));
    set(OP_SET_EQ, set_cc(0x94)); set(OP_SET_NE, set_cc(0x95)); set(OP_SET_LT, set_cc(0x9C));
    set(OP_SET_LE, set_cc(0x9E)); set(OP_SET_GT, set_cc(0x9F)); set(OP_SET_GE, set_cc(0x9D));
    { SB s; uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,1).rel(rx,PATCH_REX_B,1).db(0x85); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_REG,1).rel(mr,PATCH_MODRM_RM,1).db(0x0F).db(0x94).db(0xC0);
      uint8_t rx2=s.e.length; s.db(0x48).rel(rx2,PATCH_REX_R,0).db(0x0F).db(0xB6); uint8_t mr2=s.e.length; s.db(0xC0).rel(mr2,PATCH_MODRM_REG,0); set(OP_NOT_R, s.done()); }
    { SB s; s.db(0xE9).jmp_rel32(0); set(OP_JMP, s.done()); }
    { SB s; s.mov_to_rax(0).db(0x48).db(0xD1).db(0xE0).db(0x0F).db(0x84).jmp_rel32(1); set(OP_FTEST_JZ, s.done()); }
    { SB s; s.mov_to_rax(0).db(0x48).db(0xD1).db(0xE0).db(0x0F).db(0x85).jmp_rel32(1); set(OP_FTEST_JNZ, s.done()); }

    set(OP_INPUT_I64, call_i64(0)); set(OP_CALL_I64_1, call_i64(1)); set(OP_CALL_I64_2, call_i64(2)); set(OP_CALL_I64_3, call_i64(3));
    set(OP_CALL_F64_1, call_f64(1)); set(OP_CALL_F64_2, call_f64(2));
    { SB s; s.flag(SF_CALLS).call_prep(0).mov_to_reg(ABI_ARG0, 0).mov_imm64_reg(0, 1).db(0xFF).db(0xD0).call_done(0); set(OP_PRINT_I64, s.done()); }
    { SB s; s.flag(SF_CALLS).call_prep(0).mov_imm64_reg(ABI_ARG0, 0).mov_imm64_reg(0, 1).db(0xFF).db(0xD0).call_done(0); set(OP_PRINT_STR, s.done()); }
    { SB s; s.flag(SF_CALLS).call_prep(0).mov_imm64_reg(0, 0).db(0xFF).db(0xD0).call_done(0); set(OP_CALL_VOID, s.done()); }
    set(OP_CALL, call_jit(false, false, false)); set(OP_CALL_R1, call_jit(true, false, false));
    set(OP_CALL_SELF_R1, call_jit(true, true, false)); set(OP_CALL_SELF_R1_0, call_jit(true, true, true));

    { SB s; s.flag(SF_RET_VAL).mov_to_rax(0).db(0xE9); s.e.stub_patch_off = s.e.length; s.dw32(0); set(OP_RET_VAL, s.done()); }
    { SB s; s.flag(SF_RET_VOID).db(0x31).db(0xC0).db(0xE9); s.e.stub_patch_off = s.e.length; s.dw32(0); set(OP_RET_VOID, s.done()); }
    { SB s; s.flag(SF_XMM | SF_XRET_VAL).db(0x66); uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,0).db(0x0F).db(0x7E); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_REG,0).db(0xE9); s.e.stub_patch_off = s.e.length; s.dw32(0); set(OP_XRET_VAL, s.done()); }

    set(OP_XMOV_RR, xrr(0xF2,0x10)); set(OP_XADD_RR, xrr(0xF2,0x58)); set(OP_XSUB_RR, xrr(0xF2,0x5C));
    set(OP_XMUL_RR, xrr(0xF2,0x59)); set(OP_XDIV_RR, xrr(0xF2,0x5E)); set(OP_XSQRT_R, xrr(0xF2,0x51));
    set(OP_XI2F_R,  xrr(0xF2,0x2A)); set(OP_XF2I_R,  xrr(0xF2,0x2C)); set(OP_GP2X,    xrr(0x66,0x6E));
    { SB s; s.flag(SF_XMM).db(0x66); uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,1).rel(rx,PATCH_REX_B,0).db(0x0F).db(0x7E); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_REG,1).rel(mr,PATCH_MODRM_RM,0); set(OP_X2GP, s.done()); }
    { SB s; s.flag(SF_XMM).db(0x48).db(0xB8).dq64(0x8000000000000000ULL).db(0x66).db(0x48).db(0x0F).db(0x6E).db(0xC0);
      auto cp = xrr(0xF2,0x10); for (uint8_t i=0;i<cp.length;++i) s.db(cp.bytes[i]);
      uint8_t base_off = static_cast<uint8_t>(s.e.length - cp.length);
      for (uint8_t r=0;r<cp.reloc_count;++r) s.rel(static_cast<uint8_t>(base_off + cp.relocs[r].code_offset), cp.relocs[r].kind, cp.relocs[r].operand_idx);
      s.db(0x66); uint8_t rx=s.e.length; s.db(0x40).rel(rx,PATCH_REX_R,0).db(0x0F).db(0x57); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_REG,0);
      set(OP_XNEG_R, s.done()); }
    { SB s; s.flag(SF_XMM).db(0x48).db(0xB8).imm64_op(1).db(0x66); uint8_t rx=s.e.length; s.db(0x48).rel(rx,PATCH_REX_R,0).db(0x0F).db(0x6E); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_REG,0); set(OP_XLOAD_IMM, s.done()); }
    { SB s; s.flag(SF_XMM).db(0xF2); uint8_t rx=s.e.length; s.db(0x40).rel(rx,PATCH_REX_R,0).db(0x0F).db(0x10); uint8_t mr=s.e.length; s.db(0x83).rel(mr,PATCH_MODRM_REG,0).disp_ctx(1); set(OP_XLOAD_MEM, s.done()); }
    { SB s; s.flag(SF_XMM).db(0xF2); uint8_t rx=s.e.length; s.db(0x40).rel(rx,PATCH_REX_R,1).db(0x0F).db(0x11); uint8_t mr=s.e.length; s.db(0x83).rel(mr,PATCH_MODRM_REG,1).disp_ctx(0); set(OP_XSTORE_MEM, s.done()); }
    set(OP_XCMP_JE, xcmp_jcc(0x84)); set(OP_XCMP_JNE, xcmp_jcc(0x85)); set(OP_XCMP_JB, xcmp_jcc(0x82));
    set(OP_XCMP_JBE,xcmp_jcc(0x86)); set(OP_XCMP_JA,  xcmp_jcc(0x87)); set(OP_XCMP_JAE,xcmp_jcc(0x83));
    set(OP_XSET_EQ, xset_cc(0x94));  set(OP_XSET_NE, xset_cc(0x95));  set(OP_XSET_LT, xset_cc(0x92));
    set(OP_XSET_LE, xset_cc(0x96));  set(OP_XSET_GT, xset_cc(0x97));  set(OP_XSET_GE, xset_cc(0x93));
    { SB s; s.flag(SF_XMM).db(0x66).db(0x0F).db(0x57).db(0xC0).db(0x66); uint8_t rx=s.e.length; s.db(0x40).rel(rx,PATCH_REX_B,0).db(0x0F).db(0x2E); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,0).db(0x0F).db(0x84).jmp_rel32(1); set(OP_XTEST_JZ, s.done()); }
    { SB s; s.flag(SF_XMM).db(0x66).db(0x0F).db(0x57).db(0xC0).db(0x66); uint8_t rx=s.e.length; s.db(0x40).rel(rx,PATCH_REX_B,0).db(0x0F).db(0x2E); uint8_t mr=s.e.length; s.db(0xC0).rel(mr,PATCH_MODRM_RM,0).db(0x0F).db(0x85).jmp_rel32(1); set(OP_XTEST_JNZ, s.done()); }

    return t;
}

inline constexpr auto STENCIL_STORE = build_stencil_table();
inline constexpr const StencilEntry (&STENCIL_TABLE)[256] = STENCIL_STORE.e;

} // namespace StencilEnc
using StencilEnc::STENCIL_TABLE;

} // namespace Geemeth