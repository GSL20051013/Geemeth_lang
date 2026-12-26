#pragma once
#include "../jit/ctx.hpp"

namespace Geemeth {
namespace PForFeature {

inline bool analyze(const IrEmitter& E, size_t body_pos, std::string_view loop_var, bool explicit_pfor,
                    std::vector<std::string>& captures, std::vector<std::string>& reductions, size_t& body_end) {
    const auto& S = E.S; body_end = E.find_block_end(body_pos);
    if (S.ctx().in_pfor_worker) return false;
    StrFlatMap<bool> is_red(16), is_read(16), is_local(16), arr_written(8), arr_read(8);
    std::vector<std::string> ordered;
    int depth = 0; size_t i = body_pos;
    while (i < body_end && S.toks[i].type == Tok::Newline) ++i;
    if (i < body_end && S.toks[i].type == Tok::Indent) ++i;
    for (; i < body_end; ++i) {
        const Token& tk = S.toks[i];
        if (tk.type == Tok::Indent) { ++depth; continue; } if (tk.type == Tok::Dedent) { if (depth > 0) --depth; continue; }
        if (tk.type == Tok::Return || tk.type == Tok::Def || tk.type == Tok::Class) return false;
        if (!explicit_pfor && (tk.type == Tok::Print || tk.type == Tok::Input)) return false;
        if ((tk.type == Tok::Break || tk.type == Tok::Continue) && !depth) return false;
        if (tk.type == Tok::Ident) {
            if (i > 0 && S.toks[i - 1].type == Tok::Dot) continue;
            if (i + 1 < body_end && S.toks[i + 1].type == Tok::LParen) { if (!explicit_pfor && tk.text != "sqrt" && tk.text != "pow") return false; continue; }
            if (i + 1 < body_end && S.toks[i + 1].type == Tok::Dot) {
                if (!explicit_pfor) return false;
                if (S.ctx().var_defined.count(tk.text) && !is_read.count(tk.text)) { is_read[tk.text] = true; ordered.emplace_back(tk.text); }
                continue;
            }
            if (i + 1 < body_end && S.toks[i + 1].type == Tok::LBracket) {
                if (const ValType* vt = S.ctx().var_types.find_ptr(tk.text); vt && *vt == TY_DICT) return false;
                size_t j = i + 2; int bd = 1; while (j < body_end && bd > 0) { if (S.toks[j].type == Tok::LBracket) ++bd; else if (S.toks[j].type == Tok::RBracket) --bd; ++j; }
                bool is_w = (j < body_end && S.toks[j].type >= Tok::Assign && S.toks[j].type <= Tok::ShrAssign);
                if (!explicit_pfor) {
                    if (is_w) {
                        if (!(i + 3 < body_end && S.toks[i+2].type == Tok::Ident && S.toks[i+2].text == loop_var && S.toks[i+3].type == Tok::RBracket)) return false;
                        arr_written[tk.text] = true;
                    } else arr_read[tk.text] = true;
                    if (arr_written.count(tk.text) && arr_read.count(tk.text)) return false;
                }
                if (S.ctx().var_defined.count(tk.text) && !is_read.count(tk.text)) { is_read[tk.text] = true; ordered.emplace_back(tk.text); }
                continue;
            }
            if (tk.text == loop_var) continue;
            Tok nt = i + 1 < body_end ? S.toks[i + 1].type : Tok::Eof;
            if (S.ctx().var_defined.count(tk.text)) {
                if (!is_read.count(tk.text) && !is_red.count(tk.text)) ordered.emplace_back(tk.text);
                if (nt == Tok::PlusAssign || nt == Tok::MinusAssign) is_red[tk.text] = true;
                else if (nt >= Tok::Assign && nt <= Tok::ShrAssign) return false;
                else is_read[tk.text] = true;
            } else is_local[tk.text] = true;
        }
    }
    for (const auto& v : ordered) { if (is_red.count(v) && is_read.count(v)) return false; (is_red.count(v) ? reductions : captures).push_back(v); }
    if (captures.size() + reductions.size() > 28) return false;
    if (!explicit_pfor && !is_local.empty()) {
        int bd = 0;
        for (size_t k = body_end; k < S.toks.size(); ++k) {
            if (S.toks[k].type == Tok::Eof) break;
            if (S.toks[k].type == Tok::Indent) ++bd;
            else if (S.toks[k].type == Tok::Dedent) { if (!bd) break; --bd; }
            else if (S.toks[k].type == Tok::Ident && is_local.count(S.toks[k].text)) return false;
        }
    }
    return true;
}

inline void compile_worker(IrEmitter& E, size_t body_pos, std::string_view loop_var, bool loop_u31,
                           Val start_v, Val stop_v, const std::vector<std::string>& captures, const std::vector<std::string>& reductions) {
    auto& S = E.S; size_t wfid = S.funcs.size(); S.funcs.emplace_back();
    if (S.func_params.size() <= wfid) S.func_params.resize(wfid + 1);
    uint64_t wslot = S.engine_ptr ? S.engine_ptr->ensure_fn_slot(wfid) : 0;

    static constexpr uint8_t BASE = 192;
    auto sd = [&](uint8_t off, Val v) { E.emit(OP_STORE_MEM, BASE + off, E.as_hw(v, 0)); };
    sd(0, start_v); sd(1, stop_v);
    E.emit_imm(0, static_cast<int64_t>(wslot)); E.emit(OP_STORE_MEM, BASE + 2, 0);
    sd(3, Val{0, true, static_cast<int64_t>(captures.size())}); sd(4, Val{0, true, static_cast<int64_t>(reductions.size())});
    uint64_t fmask = 0;
    for (size_t r = 0; r < reductions.size(); ++r) if (const ValType* vt = S.ctx().var_types.find_ptr(reductions[r]); vt && *vt == TY_FLOAT) fmask |= (1ULL << r);
    E.emit_imm(0, static_cast<int64_t>(fmask)); E.emit(OP_STORE_MEM, BASE + 5, 0);

    for (size_t c = 0; c < captures.size(); ++c) {
        const auto& cn = captures[c]; const ValType* vt = S.ctx().var_types.find_ptr(cn);
        if (vt && *vt == TY_FLOAT) {
            auto [xs, xr] = E.get_xmm_var(cn);
            if (xr) E.emit(OP_XSTORE_MEM, BASE + 6 + c, xs); else { E.emit(OP_XLOAD_MEM, 0, xs); E.emit(OP_XSTORE_MEM, BASE + 6 + c, 0); }
        } else E.emit(OP_STORE_MEM, BASE + 6 + c, E.as_hw(Val{S.ctx().var_slots[cn], false, 0}, 0));
    }
    if (S.engine_ptr) {
        uint8_t dr = E.alloc_temp(), dh = E.dst_hw(dr, 0);
        E.emit(OP_LEA_FRAME, dh, BASE); E.commit_dst(dr, dh);
        E.emit(OP_CALL_I64_1, dh, E.as_hw(Val{dr, false, 0}, 1), reinterpret_cast<uint64_t>(&gsl_bridge_pfor));
    }
    for (size_t r = 0; r < reductions.size(); ++r) {
        const auto& rn = reductions[r]; uint64_t doff = BASE + 6 + captures.size() + r;
        if ((fmask >> r) & 1ULL) {
            auto [xs, xr] = E.get_xmm_var(rn); E.emit(OP_XLOAD_MEM, 0, doff);
            if (xr) E.emit(OP_XADD_RR, xs, 0); else { E.emit(OP_XLOAD_MEM, 1, xs); E.emit(OP_XADD_RR, 1, 0); E.emit(OP_XSTORE_MEM, xs, 1); }
        } else {
            uint8_t rs = S.ctx().var_slots[rn]; S.ctx().slot_u31[rs] = false;
            uint8_t tmp = E.alloc_temp(), th = E.dst_hw(tmp, 1); E.emit(OP_LOAD_MEM, th, doff); E.commit_dst(tmp, th);
            uint8_t dh = E.as_hw(Val{rs, false, 0}, 0); E.emit(OP_ADD_RR, dh, E.as_hw(Val{tmp, false, 0}, 1)); E.commit_dst(rs, dh);
        }
    }

    FuncContext wctx; wctx.fn_id = wfid; wctx.in_pfor_worker = true;
    wctx.min_spill_slot = std::max<uint8_t>(7, static_cast<uint8_t>(2 + captures.size() + reductions.size()));
    E.pre_alloc_hot(wctx, body_pos, false);
    if (!wctx.var_slots.count(loop_var)) wctx.var_slots[loop_var] = IrEmitter::alloc_slot_from(wctx);
    uint8_t w_loop = wctx.var_slots[loop_var], w_stop = IrEmitter::alloc_slot_from(wctx);
    wctx.var_defined.insert(loop_var);
    for (const auto& c : captures)   { if (!wctx.var_slots.count(c)) wctx.var_slots[c] = IrEmitter::alloc_slot_from(wctx); wctx.var_defined.insert(c); }
    for (const auto& r : reductions) { if (!wctx.var_slots.count(r)) wctx.var_slots[r] = IrEmitter::alloc_slot_from(wctx); wctx.var_defined.insert(r); }
    for (const auto& c : captures) {
        if (const ValType* vt = S.ctx().var_types.find_ptr(c)) wctx.var_types[c] = *vt;
        if (const int* vc = S.ctx().var_cls.find_ptr(c)) wctx.var_cls[c] = *vc;
        if (const uint8_t* cs = S.ctx().var_slots.find_ptr(c)) wctx.slot_u31[wctx.var_slots[c]] = S.ctx().slot_u31[*cs];
    }
    for (const auto& r : reductions) if (const ValType* vt = S.ctx().var_types.find_ptr(r)) wctx.var_types[r] = *vt;
    wctx.var_types[loop_var] = TY_INT; wctx.slot_u31[w_loop] = loop_u31; wctx.slot_u31[w_stop] = loop_u31;

    size_t saved = S.cur; S.ctx_stack.push_back(std::move(wctx));
    auto lw = [&](uint8_t ds, uint64_t off) {
        if (IrEmitter::is_hw_slot(ds)) E.emit(OP_LOAD_MEM, IrEmitter::slot_to_hw(ds), off);
        else { E.emit(OP_LOAD_MEM, 0, off); E.emit(OP_STORE_MEM, ds, 0); }
    };
    lw(w_loop, 0); lw(w_stop, 1);
    for (size_t c = 0; c < captures.size(); ++c) {
        const auto& cn = captures[c]; const ValType* vt = S.ctx().var_types.find_ptr(cn);
        if (vt && *vt == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(cn); if (xr) E.emit(OP_XLOAD_MEM, xs, 2 + c); else { E.emit(OP_XLOAD_MEM, 0, 2 + c); E.emit(OP_XSTORE_MEM, xs, 0); } }
        else lw(S.ctx().var_slots[cn], 2 + c);
    }
    for (size_t r = 0; r < reductions.size(); ++r) {
        const auto& rn = reductions[r]; const ValType* vt = S.ctx().var_types.find_ptr(rn);
        if (vt && *vt == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(rn); E.store_xmm(xs, xr, Val{0, true, 0, -1, TY_FLOAT}); }
        else E.store_val(S.ctx().var_slots[rn], Val{0, true, 0});
    }

    uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{w_loop, false, 0}, 0), E.as_hw(Val{w_stop, false, 0}, 1), 0);
    uint32_t lb = static_cast<uint32_t>(S.lines().size());
    size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
    S.cur = body_pos; S.cb_block(S);
    uint32_t ct = static_cast<uint32_t>(S.lines().size());
    while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
    if (IrEmitter::is_hw_slot(w_loop)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(w_loop), 1); else E.emit(OP_ADD_MEM_I8, w_loop, 1);
    E.emit(OP_CMP_JL, E.as_hw(Val{w_loop, false, 0}, 0), E.as_hw(Val{w_stop, false, 0}, 1), lb);
    uint32_t el = static_cast<uint32_t>(S.lines().size()); E.patch_jmp(eg, el);
    while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }

    for (size_t r = 0; r < reductions.size(); ++r) {
        const auto& rn = reductions[r]; uint64_t oo = 2 + captures.size() + r;
        const ValType* vt = S.ctx().var_types.find_ptr(rn);
        if (vt && *vt == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(rn); if (xr) E.emit(OP_XSTORE_MEM, oo, xs); else { E.emit(OP_XLOAD_MEM, 0, xs); E.emit(OP_XSTORE_MEM, oo, 0); } }
        else E.emit(OP_STORE_MEM, oo, E.as_hw(Val{S.ctx().var_slots[rn], false, 0}, 0));
    }
    E.emit(OP_RET_VOID);
    size_t after = S.cur; S.ctx_stack.pop_back(); S.cur = (after > saved) ? after : saved;
}

} // namespace PForFeature
} // namespace Geemeth
