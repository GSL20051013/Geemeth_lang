#pragma once
#include "ctx.hpp"

namespace Geemeth {
namespace OptPass {

inline int jmp_rel_idx(uint8_t op) noexcept {
    const StencilEntry& st = STENCIL_TABLE[op];
    for (int r = 0; r < st.reloc_count; ++r) if (st.relocs[r].kind == PATCH_REL32_JMP) return r;
    return -1;
}

inline void adjust_jumps_erase(std::vector<BytecodeLine>& lines, size_t del_pos) noexcept {
    for (size_t i = 0; i < lines.size(); ++i) {
        int r = jmp_rel_idx(lines[i].opcodes[0]); if (r < 0) continue;
        uint8_t oi = STENCIL_TABLE[lines[i].opcodes[0]].relocs[r].operand_idx;
        if (lines[i].operands[oi] > del_pos) --lines[i].operands[oi];
    }
}

inline void adjust_jumps_insert(std::vector<BytecodeLine>& lines, size_t ins_pos) noexcept {
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i == ins_pos) continue;
        int r = jmp_rel_idx(lines[i].opcodes[0]); if (r < 0) continue;
        uint8_t oi = STENCIL_TABLE[lines[i].opcodes[0]].relocs[r].operand_idx;
        uint64_t& tgt = lines[i].operands[oi];
        if (tgt > ins_pos || (tgt == ins_pos && i > ins_pos)) ++tgt;
    }
}

// Explicit list safety checker: returns true ONLY if the loop body never reallocates ListObj->data
// (no .append/.insert/.extend/.clear, no calls to unknown functions, no reassignment of list_hw_reg).
inline bool is_list_data_loop_invariant(const std::vector<BytecodeLine>& lines, size_t loop_start, size_t loop_end, uint8_t list_hw_reg) noexcept {
    for (size_t i = loop_start; i <= loop_end && i < lines.size(); ++i) {
        uint8_t op = lines[i].opcodes[0];
        if (STENCIL_TABLE[op].flags & SF_CALLS) {
            if (op != OP_ARR_GET_CHK && op != OP_ARR_SET_CHK && op != OP_DIV_RR && op != OP_MOD_RR) return false;
        }
        if (op == OP_MOV_RR || op == OP_ADD_RR || op == OP_SUB_RR || op == OP_LOAD_IMM32_R || op == OP_LOAD_IMM_R || op == OP_LOAD_MEM) {
            if (lines[i].operands[0] == list_hw_reg) return false;
        }
    }
    return true;
}

inline void eliminate_self_moves(std::vector<BytecodeLine>& lines) {
    std::vector<bool> has_jmp(lines.size() + 1, false);
    for (const auto& l : lines) {
        int r = jmp_rel_idx(l.opcodes[0]);
        if (r >= 0) {
            size_t t = static_cast<size_t>(l.operands[STENCIL_TABLE[l.opcodes[0]].relocs[r].operand_idx]);
            if (t <= lines.size()) has_jmp[t] = true;
        }
    }
    for (size_t i = 0; i < lines.size();) {
        uint8_t op = lines[i].opcodes[0];
        if ((op == OP_MOV_RR || op == OP_XMOV_RR) && lines[i].operands[0] == lines[i].operands[1] && !has_jmp[i]) {
            lines.erase(lines.begin() + static_cast<ptrdiff_t>(i));
            adjust_jumps_erase(lines, i);
            has_jmp.erase(has_jmp.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
}

inline void hoist_loop_constants(std::vector<BytecodeLine>& lines) {
    if (lines.size() < 4) return;
    uint16_t used_xmm = 0;
    for (const auto& l : lines) {
        uint8_t op = l.opcodes[0]; const StencilEntry& st = STENCIL_TABLE[op];
        if (st.flags & SF_XMM) {
            for (int r = 0; r < st.reloc_count; ++r) {
                uint64_t reg = l.operands[st.relocs[r].operand_idx];
                if (st.relocs[r].kind >= PATCH_REX_R && st.relocs[r].kind <= PATCH_OP_ADD_REG && reg >= 6 && reg <= 15)
                    used_xmm |= static_cast<uint16_t>(1u << reg);
            }
        }
    }

    for (size_t back = 1; back < lines.size(); ++back) {
        int r = jmp_rel_idx(lines[back].opcodes[0]); if (r < 0) continue;
        size_t hdr = static_cast<size_t>(lines[back].operands[STENCIL_TABLE[lines[back].opcodes[0]].relocs[r].operand_idx]);
        if (hdr >= back) continue;

        bool has_unsafe_c_call = false;
        for (size_t k = hdr; k <= back; ++k) {
            uint8_t op = lines[k].opcodes[0];
            if (STENCIL_TABLE[op].flags & SF_CALLS) {
                if constexpr (!ABI_WIN64) { has_unsafe_c_call = true; break; }
                else if (op == OP_CALL || op == OP_CALL_R1 || op == OP_CALL_SELF_R1 || op == OP_CALL_SELF_R1_0) { has_unsafe_c_call = true; break; }
            }
        }
        if (has_unsafe_c_call) continue;

        std::vector<bool> is_jmp_tgt(lines.size() + 1, false);
        for (size_t k = 0; k < lines.size(); ++k) {
            int kr = jmp_rel_idx(lines[k].opcodes[0]); if (kr < 0) continue;
            size_t t = static_cast<size_t>(lines[k].operands[STENCIL_TABLE[lines[k].opcodes[0]].relocs[kr].operand_idx]);
            if (t <= lines.size()) is_jmp_tgt[t] = true;
        }

        for (size_t i = hdr; i + 1 <= back; ++i) {
            if (lines[i].opcodes[0] != OP_XLOAD_IMM || is_jmp_tgt[i] || is_jmp_tgt[i + 1]) continue;
            uint64_t sc = lines[i].operands[0], imm = lines[i].operands[1];
            uint8_t nop = lines[i + 1].opcodes[0];
            bool pure_xmm_use = (nop == OP_XADD_RR || nop == OP_XSUB_RR || nop == OP_XMUL_RR || nop == OP_XDIV_RR ||
                                 (nop >= OP_XCMP_JE && nop <= OP_XCMP_JAE)) && lines[i + 1].operands[1] == sc;
            if (!pure_xmm_use) continue;

            uint8_t free_xr = 0;
            for (uint8_t xr = 6; xr <= 15; ++xr) if (!(used_xmm & (1u << xr))) { free_xr = xr; break; }
            if (!free_xr) break;
            used_xmm |= static_cast<uint16_t>(1u << free_xr);

            BytecodeLine hl{}; hl.op_count = 1; hl.opcodes[0] = OP_XLOAD_IMM; hl.operands[0] = free_xr; hl.operands[1] = imm;
            lines[i + 1].operands[1] = free_xr;
            lines.erase(lines.begin() + static_cast<ptrdiff_t>(i));
            adjust_jumps_erase(lines, i);
            --back;
            lines.insert(lines.begin() + static_cast<ptrdiff_t>(hdr), hl);
            adjust_jumps_insert(lines, hdr);
            ++hdr; ++back;
        }
    }
}

inline void try_inline_self_ir(std::vector<BytecodeLine>& lines) {
    if (lines.size() < 4 || lines.size() > 32) return;
    int max_vi = -1; size_t call_pos = SIZE_MAX;
    for (size_t li = 0; li < lines.size(); ++li) {
        uint8_t op = lines[li].opcodes[0]; const StencilEntry& st = STENCIL_TABLE[op];
        if (st.flags & SF_XMM) return;
        if (op == OP_LOAD_MEM || op == OP_STORE_MEM || op == OP_ADD_MEM_I8 || op == OP_LEA_FRAME) return;
        if (op == OP_CALL_SELF_R1_0 && call_pos == SIZE_MAX) call_pos = li;
        for (int r = 0; r < st.reloc_count; ++r) {
            const auto& rel = st.relocs[r];
            if (rel.kind >= PATCH_REX_R && rel.kind <= PATCH_OP_ADD_REG) {
                uint64_t reg = lines[li].operands[rel.operand_idx];
                for (int vi = 0; vi < 7; ++vi) if (reg == CompilerState::HW_VAR_REGS[vi] && vi > max_vi) max_vi = vi;
            }
        }
    }
    if (call_pos == SIZE_MAX || max_vi < 0) return;
    int shift = max_vi + 1; if (shift + max_vi >= 7) return;
    size_t orig_len = (lines.back().opcodes[0] == OP_RET_VOID) ? (lines.size() - 1) : lines.size();
    if (call_pos >= orig_len) return;
    std::vector<BytecodeLine> orig(lines.begin(), lines.begin() + static_cast<ptrdiff_t>(orig_len));
    uint64_t dh_dst = orig[call_pos].operands[2], hw_arg0 = orig[call_pos].operands[3];
    auto remap = [&](uint64_t reg) noexcept -> uint64_t {
        for (int vi = 0; vi <= max_vi; ++vi) if (reg == CompilerState::HW_VAR_REGS[vi]) return CompilerState::HW_VAR_REGS[vi + shift];
        return reg;
    };
    std::vector<BytecodeLine> clone; clone.reserve(orig.size() + 4);
    std::vector<size_t> o2c(orig_len + 1, 0); std::vector<std::pair<size_t, size_t>> ret_jmps;
    for (size_t i = 0; i < orig_len; ++i) {
        o2c[i] = clone.size(); BytecodeLine bl = orig[i]; uint8_t op = bl.opcodes[0];
        if (op == OP_RET_VAL) {
            uint64_t rr = remap(bl.operands[0]);
            if (rr != dh_dst) { BytecodeLine mv{}; mv.op_count=1; mv.opcodes[0]=OP_MOV_RR; mv.operands[0]=dh_dst; mv.operands[1]=rr; clone.push_back(mv); }
            BytecodeLine jp{}; jp.op_count=1; jp.opcodes[0]=OP_JMP; ret_jmps.push_back({clone.size(), 0}); clone.push_back(jp); continue;
        }
        if (op == OP_RET_VOID) { BytecodeLine jp{}; jp.op_count=1; jp.opcodes[0]=OP_JMP; ret_jmps.push_back({clone.size(), 0}); clone.push_back(jp); continue; }
        if (i == 0 && op == OP_MOV_RR) { bl.operands[0] = remap(bl.operands[0]); bl.operands[1] = hw_arg0; clone.push_back(bl); continue; }
        const StencilEntry& st = STENCIL_TABLE[op]; bool rem[5] = {};
        for (int r = 0; r < st.reloc_count; ++r) {
            const auto& rel = st.relocs[r];
            if (rel.kind >= PATCH_REX_R && rel.kind <= PATCH_OP_ADD_REG && !rem[rel.operand_idx]) { bl.operands[rel.operand_idx] = remap(bl.operands[rel.operand_idx]); rem[rel.operand_idx] = true; }
        }
        clone.push_back(bl);
    }
    o2c[orig_len] = clone.size(); size_t cb = call_pos, ac = cb + clone.size();
    for (size_t ci = 0; ci < clone.size(); ++ci) {
        int r = jmp_rel_idx(clone[ci].opcodes[0]); if (r < 0) continue;
        bool irj = false; for (auto& rj : ret_jmps) if (rj.first == ci) { irj = true; break; }
        uint8_t oi = STENCIL_TABLE[clone[ci].opcodes[0]].relocs[r].operand_idx;
        size_t ot = static_cast<size_t>(clone[ci].operands[oi]);
        clone[ci].operands[oi] = irj ? ac : (ot <= orig_len ? (cb + o2c[ot]) : ac);
    }
    int64_t delta = static_cast<int64_t>(clone.size()) - 1;
    for (size_t li = 0; li < lines.size(); ++li) if (li != call_pos) {
        int r = jmp_rel_idx(lines[li].opcodes[0]); if (r < 0) continue;
        uint8_t oi = STENCIL_TABLE[lines[li].opcodes[0]].relocs[r].operand_idx;
        if (lines[li].operands[oi] > call_pos)
            lines[li].operands[oi] = static_cast<uint64_t>(static_cast<int64_t>(lines[li].operands[oi]) + delta);
    }
    lines.erase(lines.begin() + static_cast<ptrdiff_t>(call_pos));
    lines.insert(lines.begin() + static_cast<ptrdiff_t>(call_pos), clone.begin(), clone.end());
}

inline void optimize_function(std::vector<BytecodeLine>& lines, bool allow_self_inline) {
    eliminate_self_moves(lines);
    hoist_loop_constants(lines);
    if (allow_self_inline) try_inline_self_ir(lines);
    for (uint32_t i = 0; i < static_cast<uint32_t>(lines.size()); ++i) lines[i].line_id = i;
}

} // namespace OptPass
} // namespace Geemeth