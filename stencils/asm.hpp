#pragma once
#include <cstdint>

namespace Geemeth {

enum PatchKind : uint8_t {
    PATCH_NONE = 0, PATCH_REX_R, PATCH_REX_B, PATCH_REX_X,
    PATCH_MODRM_REG, PATCH_MODRM_RM, PATCH_SIB_INDEX, PATCH_SIB_BASE,
    PATCH_OP_ADD_REG, PATCH_IMM8, PATCH_IMM32, PATCH_IMM64,
    PATCH_DISP32_CTX, PATCH_REL32_JMP, PATCH_SELF_REL32,
    PATCH_META_BYTE0, PATCH_META_BYTE1, PATCH_META_DISP32_HI
};

enum StencilFlags : uint8_t {
    SF_NONE     = 0,
    SF_CALLS    = 1 << 0,
    SF_XMM      = 1 << 1,
    SF_RET_VAL  = 1 << 2,
    SF_RET_VOID = 1 << 3,
    SF_XRET_VAL = 1 << 4,
    SF_OOB_GET  = 1 << 5,
    SF_OOB_SET  = 1 << 6,
    SF_DIV0_CHK = 1 << 7
};

struct PatchReloc   { uint8_t code_offset; PatchKind kind; uint8_t operand_idx; };
struct StencilEntry {
    uint8_t    bytes[256]{};
    uint8_t    length{0};
    uint8_t    reloc_count{0};
    uint8_t    flags{0};
    uint8_t    stub_patch_off{0};
    uint8_t    stub_resume_off{0};
    PatchReloc relocs[20]{};
};
struct FixedStencil { uint8_t bytes[64]{}; uint8_t length{0}; uint8_t fn_off{0}; };

#if defined(_WIN32)
inline constexpr bool ABI_WIN64 = true;
inline constexpr uint8_t ABI_ARG0 = 1; // rcx
inline constexpr uint8_t ABI_ARG1 = 2; // rdx
inline constexpr uint8_t ABI_ARG2 = 8; // r8
#else
inline constexpr bool ABI_WIN64 = false;
inline constexpr uint8_t ABI_ARG0 = 7; // rdi
inline constexpr uint8_t ABI_ARG1 = 6; // rsi
inline constexpr uint8_t ABI_ARG2 = 2; // rdx
#endif

struct SB {
    StencilEntry e{};

    consteval SB& flag(uint8_t f) { e.flags |= f; return *this; }
    consteval SB& db(uint8_t b) { e.bytes[e.length++] = b; return *this; }
    consteval SB& dw32(uint32_t v = 0) {
        for (int i = 0; i < 4; ++i) db(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
        return *this;
    }
    consteval SB& dq64(uint64_t v = 0) {
        for (int i = 0; i < 8; ++i) db(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
        return *this;
    }
    consteval SB& rel(uint8_t off, PatchKind k, uint8_t op) {
        e.relocs[e.reloc_count++] = { off, k, op }; return *this;
    }
    consteval SB& imm8_op(uint8_t op, uint8_t v = 0) { rel(e.length, PATCH_IMM8, op); return db(v); }
    consteval SB& imm32_op(uint8_t op, uint32_t v = 0) { rel(e.length, PATCH_IMM32, op); return dw32(v); }
    consteval SB& imm64_op(uint8_t op, uint64_t v = 0) { rel(e.length, PATCH_IMM64, op); return dq64(v); }
    consteval SB& disp_ctx(uint8_t op) { rel(e.length, PATCH_DISP32_CTX, op); return dw32(0); }
    consteval SB& jmp_rel32(uint8_t op) { rel(e.length, PATCH_REL32_JMP, op); return dw32(0); }
    consteval SB& self_rel32(uint8_t op) { rel(e.length, PATCH_SELF_REL32, op); return dw32(0); }

    consteval SB& push_reg(uint8_t r) { if (r >= 8) db(0x41); return db(static_cast<uint8_t>(0x50 + (r & 7))); }
    consteval SB& pop_reg(uint8_t r)  { if (r >= 8) db(0x41); return db(static_cast<uint8_t>(0x58 + (r & 7))); }
    consteval SB& push_op(uint8_t op) {
        uint8_t rx = e.length; db(0x40); rel(rx, PATCH_REX_B, op);
        uint8_t po = e.length; db(0x50); rel(po, PATCH_OP_ADD_REG, op); return *this;
    }
    consteval SB& mov_rr_fix(uint8_t d, uint8_t s) {
        db(static_cast<uint8_t>(0x48 | ((s >> 3) << 2) | (d >> 3)));
        db(0x89); return db(static_cast<uint8_t>(0xC0 | ((s & 7) << 3) | (d & 7)));
    }
    consteval SB& mov_to_reg(uint8_t fixed_dst, uint8_t src_op) {
        uint8_t rx = e.length; db(static_cast<uint8_t>(0x48 | (fixed_dst >> 3))); rel(rx, PATCH_REX_R, src_op);
        db(0x89); uint8_t mr = e.length; db(static_cast<uint8_t>(0xC0 | (fixed_dst & 7))); rel(mr, PATCH_MODRM_REG, src_op);
        return *this;
    }
    consteval SB& mov_from_rax(uint8_t dst_op) {
        uint8_t rx = e.length; db(0x48); rel(rx, PATCH_REX_B, dst_op);
        db(0x89); uint8_t mr = e.length; db(0xC0); rel(mr, PATCH_MODRM_RM, dst_op);
        return *this;
    }
    consteval SB& mov_from_rdx(uint8_t dst_op) {
        uint8_t rx = e.length; db(0x48); rel(rx, PATCH_REX_B, dst_op);
        db(0x89); uint8_t mr = e.length; db(0xD0); rel(mr, PATCH_MODRM_RM, dst_op);
        return *this;
    }
    consteval SB& mov_to_rax(uint8_t src_op) { return mov_to_reg(0, src_op); }
    consteval SB& mov_to_rdx(uint8_t src_op) { return mov_to_reg(2, src_op); }
    consteval SB& mov_imm64_reg(uint8_t r, uint8_t op_idx) {
        db(static_cast<uint8_t>(0x48 | (r >> 3))); db(static_cast<uint8_t>(0xB8 + (r & 7)));
        return imm64_op(op_idx);
    }
    consteval SB& lea_rbx_disp(uint8_t dst_r, uint8_t op_idx) {
        db(static_cast<uint8_t>(0x48 | ((dst_r >> 3) << 2))); db(0x8D);
        db(static_cast<uint8_t>(0x83 | ((dst_r & 7) << 3))); return disp_ctx(op_idx);
    }
    consteval SB& sub_rsp(uint8_t n) { db(0x48); db(0x83); db(0xEC); return db(n); }
    consteval SB& add_rsp(uint8_t n) { db(0x48); db(0x83); db(0xC4); return db(n); }
    consteval SB& sub_rsp32(uint32_t n) { db(0x48); db(0x81); db(0xEC); return dw32(n); }
    consteval SB& add_rsp32(uint32_t n) { db(0x48); db(0x81); db(0xC4); return dw32(n); }
    consteval SB& save_gp() {
        if constexpr (!ABI_WIN64) { push_reg(6); push_reg(7); }
        push_reg(8); push_reg(9); push_reg(10); return push_reg(11);
    }
    consteval SB& restore_gp() {
        pop_reg(11); pop_reg(10); pop_reg(9); pop_reg(8);
        if constexpr (!ABI_WIN64) { pop_reg(7); pop_reg(6); }
        return *this;
    }
    consteval SB& call_prep(uint8_t extra_stack = 0) {
        save_gp();
        if constexpr (ABI_WIN64) sub_rsp(static_cast<uint8_t>(0x20 + extra_stack));
        else if (extra_stack) sub_rsp(extra_stack);
        return *this;
    }
    consteval SB& call_done(uint8_t extra_stack = 0) {
        if constexpr (ABI_WIN64) add_rsp(static_cast<uint8_t>(0x20 + extra_stack));
        else if (extra_stack) add_rsp(extra_stack);
        return restore_gp();
    }
    consteval SB& xmm_mem(uint8_t op, uint8_t xmm_r, uint32_t disp) {
        db(0xF3); if (xmm_r >= 8) db(0x44); db(0x0F); db(op);
        if (disp < 0x80) {
            db(static_cast<uint8_t>(0x44 | ((xmm_r & 7) << 3))); db(0x24); db(static_cast<uint8_t>(disp));
        } else {
            db(static_cast<uint8_t>(0x84 | ((xmm_r & 7) << 3))); db(0x24); dw32(disp);
        }
        return *this;
    }
    consteval SB& movsd_to_xmm(uint8_t fx, uint8_t src_op) {
        db(0xF2); uint8_t rx = e.length; db(static_cast<uint8_t>(0x40 | ((fx >> 3) << 2))); rel(rx, PATCH_REX_B, src_op);
        db(0x0F); db(0x10); uint8_t mr = e.length; db(static_cast<uint8_t>(0xC0 | ((fx & 7) << 3))); rel(mr, PATCH_MODRM_RM, src_op);
        return *this;
    }
    consteval SB& movsd_from_xmm(uint8_t dst_op, uint8_t fx) {
        db(0xF2); uint8_t rx = e.length; db(static_cast<uint8_t>(0x40 | (fx >> 3))); rel(rx, PATCH_REX_R, dst_op);
        db(0x0F); db(0x10); uint8_t mr = e.length; db(static_cast<uint8_t>(0xC0 | (fx & 7))); rel(mr, PATCH_MODRM_REG, dst_op);
        return *this;
    }
    consteval SB& movsd_fix(uint8_t d, uint8_t s) {
        db(0xF2); db(static_cast<uint8_t>(0x40 | ((d >> 3) << 2) | (s >> 3)));
        db(0x0F); db(0x10); return db(static_cast<uint8_t>(0xC0 | ((d & 7) << 3) | (s & 7)));
    }
    consteval StencilEntry done() const { return e; }
};

inline constexpr uint8_t PROLOGUE_REGS[7] = { 12, 13, 14, 15, 5, 6, 7 };

consteval FixedStencil make_prologue(bool need_stack, uint8_t k) {
    SB s; s.push_reg(3);
    for (uint8_t i = 0; i < k; ++i) s.push_reg(PROLOGUE_REGS[i]);
    if constexpr (ABI_WIN64) { if (need_stack) s.sub_rsp((k & 1) ? 0x28 : 0x20); }
    else { if (need_stack && (k & 1)) s.sub_rsp(0x08); }
    s.mov_rr_fix(3, ABI_ARG0);
    FixedStencil f{}; for (uint8_t i = 0; i < s.e.length; ++i) f.bytes[i] = s.e.bytes[i]; f.length = s.e.length; return f;
}

consteval FixedStencil make_epilogue(bool need_stack, uint8_t k) {
    SB s;
    if constexpr (ABI_WIN64) { if (need_stack) s.add_rsp((k & 1) ? 0x28 : 0x20); }
    else { if (need_stack && (k & 1)) s.add_rsp(0x08); }
    for (int i = static_cast<int>(k) - 1; i >= 0; --i) s.pop_reg(PROLOGUE_REGS[i]);
    s.pop_reg(3); s.db(0xC3);
    FixedStencil f{}; for (uint8_t i = 0; i < s.e.length; ++i) f.bytes[i] = s.e.bytes[i]; f.length = s.e.length; return f;
}

consteval FixedStencil make_cold_stub(int kind) { // 0=OOB_GET, 1=OOB_SET, 2=DIV0
    SB s; s.save_gp();
    if (kind == 0) { s.mov_rr_fix(ABI_ARG0, 0); if constexpr (!ABI_WIN64) s.mov_rr_fix(ABI_ARG1, 2); }
    else if (kind == 1) {
        if constexpr (ABI_WIN64) { s.db(0x4C); s.db(0x8B); s.db(0x44); s.db(0x24); s.db(0x20); s.mov_rr_fix(ABI_ARG0, 0); }
        else { s.mov_rr_fix(ABI_ARG0, 0); s.mov_rr_fix(ABI_ARG1, 2); s.db(0x48); s.db(0x8B); s.db(0x54); s.db(0x24); s.db(0x30); }
    }
    uint8_t fn_off = static_cast<uint8_t>(s.e.length + 2);
    s.db(0x48); s.db(0xB8); s.dq64(0);
    if constexpr (ABI_WIN64) s.sub_rsp(kind == 1 ? 0x28 : 0x20);
    else if (kind == 1) s.sub_rsp(0x08);
    s.db(0xFF); s.db(0xD0);
    if constexpr (ABI_WIN64) s.add_rsp(kind == 1 ? 0x28 : 0x20);
    else if (kind == 1) s.add_rsp(0x08);
    s.restore_gp();
    if (kind == 1) s.add_rsp(0x08);
    if (kind == 2) { s.db(0x31); s.db(0xC0); s.db(0x31); s.db(0xD2); }
    s.db(0xE9); s.dw32(0);
    FixedStencil f{}; for (uint8_t i = 0; i < s.e.length; ++i) f.bytes[i] = s.e.bytes[i]; f.length = s.e.length; f.fn_off = fn_off; return f;
}

template <int K> consteval auto make_pro_row(bool ns) { return make_prologue(ns, K); }

inline constexpr FixedStencil PROLOGUE_TABLE[2][8] = {
    { make_prologue(0,0), make_prologue(0,1), make_prologue(0,2), make_prologue(0,3), make_prologue(0,4), make_prologue(0,5), make_prologue(0,6), make_prologue(0,7) },
    { make_prologue(1,0), make_prologue(1,1), make_prologue(1,2), make_prologue(1,3), make_prologue(1,4), make_prologue(1,5), make_prologue(1,6), make_prologue(1,7) }
};
inline constexpr FixedStencil EPILOGUE_TABLE[2][8] = {
    { make_epilogue(0,0), make_epilogue(0,1), make_epilogue(0,2), make_epilogue(0,3), make_epilogue(0,4), make_epilogue(0,5), make_epilogue(0,6), make_epilogue(0,7) },
    { make_epilogue(1,0), make_epilogue(1,1), make_epilogue(1,2), make_epilogue(1,3), make_epilogue(1,4), make_epilogue(1,5), make_epilogue(1,6), make_epilogue(1,7) }
};
inline constexpr FixedStencil COLD_STUBS[3] = { make_cold_stub(0), make_cold_stub(1), make_cold_stub(2) };

} // namespace Geemeth