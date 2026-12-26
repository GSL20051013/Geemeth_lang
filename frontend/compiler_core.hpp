#pragma once
#include "../features/str.hpp"
#include "../features/list.hpp"
#include "../features/dict.hpp"
#include "../features/set.hpp"
#include "../features/file_io.hpp"
#include "../features/oop.hpp"
#include "../features/pfor.hpp"
#include "../features/builtins.hpp"
#include "../libs/all.hpp"
#include <climits>

namespace Geemeth {

extern "C" inline int64_t gsl_bridge_call_fn_ctx(int64_t fn_slot_addr, int64_t ctx_ptr) noexcept {
    if (!fn_slot_addr) return 0;
    if (fn_slot_addr & 1LL) {
        using CFn1 = int64_t (*)(int64_t);
        return reinterpret_cast<CFn1>(fn_slot_addr & ~1LL)(reinterpret_cast<int64_t*>(ctx_ptr)[0]);
    }
    auto* slot = reinterpret_cast<std::atomic<JITFunc>*>(fn_slot_addr);
    JITFunc fn = slot->load(std::memory_order_acquire);
    while (!fn) { cpu_pause(); fn = slot->load(std::memory_order_acquire); }
    int64_t* c = reinterpret_cast<int64_t*>(ctx_ptr);
#if defined(_WIN32)
    using FnR1 = int64_t (*)(int64_t*, int64_t);
    return reinterpret_cast<FnR1>(fn)(c, c[0]);
#else
    using FnR1 = int64_t (*)(int64_t*, int64_t, int64_t);
    return reinterpret_cast<FnR1>(fn)(c, 0, c[0]);
#endif
}

class Compiler {
protected:
    CompilerState S;
    IrEmitter     E{S};

    void compile_block() {
        S.skip_newlines();
        if (!S.match(Tok::Indent)) { statement(); return; }
        while (S.peek().type != Tok::Dedent && S.peek().type != Tok::Eof) {
            if (S.peek().type == Tok::Newline) { S.advance(); continue; }
            statement(); S.skip_newlines();
        }
        S.match(Tok::Dedent);
    }

    Val emit_call_to_fid(size_t fid, const std::vector<Val>& pos, const std::vector<std::pair<std::string, Val>>& kw,
                         int ts, bool tx, int rcls, ValType rty) {
        static constexpr uint64_t FADV = 192;
        const auto* pp = (fid < S.func_params.size()) ? &S.func_params[fid] : nullptr;
        size_t np = pp ? pp->size() : pos.size();
        std::vector<Val> fa(std::max(np, pos.size())); std::vector<bool> bound(fa.size(), false);
        for (size_t i = 0; i < pos.size(); ++i) { fa[i] = pos[i]; bound[i] = true; }
        if (pp) {
            for (const auto& [kn, kv] : kw) for (size_t i = 0; i < np; ++i) if ((*pp)[i].name == kn) { fa[i] = kv; bound[i] = true; break; }
            for (size_t i = 0; i < np; ++i) {
                if (!bound[i] && (*pp)[i].has_default) {
                    Val dv = (*pp)[i].default_val;
                    if (dv.type == TY_STR && dv.slot == 1) {
                        const char* sp = S.string_arena[static_cast<size_t>(dv.cls_idx)];
                        fa[i] = E.call_c2(&alloc_str_bytes, Val{0,true,reinterpret_cast<int64_t>(sp)}, Val{0,true,dv.imm}, TY_STR);
                    } else fa[i] = dv;
                    bound[i] = true;
                }
                if (bound[i] && (*pp)[i].type == TY_STR && fa[i].type == TY_STR8) fa[i] = StrFeature::promote(E, fa[i]);
                if (bound[i] && (*pp)[i].type == TY_FLOAT && fa[i].type != TY_FLOAT) fa[i] = E.promote_float(fa[i]);
            }
        }
        bool use_r1 = (pp && !pp->empty() && (*pp)[0].type != TY_FLOAT && !fa.empty() && S.engine_ptr);
        for (size_t i = use_r1 ? 1 : 0; i < fa.size(); ++i) {
            if (fa[i].type == TY_FLOAT) E.emit(OP_XSTORE_MEM, FADV + i, E.as_xmm(fa[i], 0));
            else E.emit(OP_STORE_MEM, FADV + i, E.as_hw(fa[i], 0));
        }
        uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp();
        if (S.engine_ptr) {
            uint8_t dh = E.dst_hw(dst, 0);
            uint64_t fslot = S.engine_ptr->ensure_fn_slot(fid);
            if (use_r1 && fa.size() == 1 && fid == S.ctx().fn_id && rty != TY_FLOAT) {
                E.emit(S.next_call_no_live_temps ? OP_CALL_SELF_R1_0 : OP_CALL_SELF_R1, FADV, 0, dh, E.as_hw(fa[0], 2));
            } else if (use_r1) {
                E.emit(OP_CALL_R1, FADV, fslot, dh, E.as_hw(fa[0], 2));
            } else {
                E.emit(OP_CALL, FADV, fslot, dh);
            }
            if (rty == TY_FLOAT) {
                uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp();
                E.emit(OP_GP2X, dx, dh);
                return Val{dx, false, 0, rcls, TY_FLOAT, false, true};
            }
            E.commit_dst(dst, dh);
        }
        return Val{dst, false, 0, rcls, rty};
    }

    Val emit_call_fn_val(Val fn_v, const std::vector<Val>& pos, int ts, bool tx) {
        static constexpr uint64_t FADV = 192;
        for (size_t i = 0; i < pos.size(); ++i) {
            if (pos[i].type == TY_FLOAT) E.emit(OP_XSTORE_MEM, FADV + i, E.as_xmm(pos[i], 0));
            else E.emit(OP_STORE_MEM, FADV + i, E.as_hw(pos[i], 0));
        }
        uint8_t lr = E.alloc_temp(), lh = E.dst_hw(lr, 0);
        E.emit(OP_LEA_FRAME, lh, FADV); E.commit_dst(lr, lh);
        return E.call_c2(&gsl_bridge_call_fn_ctx, fn_v, Val{lr, false, 0}, TY_INT, (!tx)?ts:-1);
    }

    void try_inline_self_ir(size_t fid) {
        auto& lines = S.funcs[fid].lines;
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
        std::vector<BytecodeLine> orig(lines.begin(), lines.begin() + orig_len);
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
            const StencilEntry& st = STENCIL_TABLE[clone[ci].opcodes[0]];
            for (int r = 0; r < st.reloc_count; ++r) if (st.relocs[r].kind == PATCH_REL32_JMP) {
                bool irj = false; for (auto& rj : ret_jmps) if (rj.first == ci) { irj = true; break; }
                size_t ot = static_cast<size_t>(clone[ci].operands[st.relocs[r].operand_idx]);
                clone[ci].operands[st.relocs[r].operand_idx] = irj ? ac : (ot <= orig_len ? (cb + o2c[ot]) : ac);
                break;
            }
        }
        int64_t delta = static_cast<int64_t>(clone.size()) - 1;
        for (size_t li = 0; li < lines.size(); ++li) if (li != call_pos) {
            const StencilEntry& st = STENCIL_TABLE[lines[li].opcodes[0]];
            for (int r = 0; r < st.reloc_count; ++r) if (st.relocs[r].kind == PATCH_REL32_JMP) {
                if (lines[li].operands[st.relocs[r].operand_idx] > call_pos)
                    lines[li].operands[st.relocs[r].operand_idx] = static_cast<uint64_t>(static_cast<int64_t>(lines[li].operands[st.relocs[r].operand_idx]) + delta);
                break;
            }
        }
        lines.erase(lines.begin() + call_pos); lines.insert(lines.begin() + call_pos, clone.begin(), clone.end());
        for (uint32_t i = 0; i < static_cast<uint32_t>(lines.size()); ++i) lines[i].line_id = i;
    }

    Val compile_lambda() {
        size_t fid = S.funcs.size(); S.funcs.emplace_back();
        if (S.func_params.size() <= fid) S.func_params.resize(fid + 1);
        uint64_t fslot = S.engine_ptr ? S.engine_ptr->ensure_fn_slot(fid) : 0;
        FuncContext fc; fc.fn_id = fid;
        std::vector<ParamInfo> params; uint8_t pc = 0;
        while (S.peek().type != Tok::Colon && S.peek().type != Tok::Eof) {
            std::string pn(S.advance().text);
            bool hd = false; Val dv{};
            if (S.match(Tok::Assign)) { hd = true; dv = expr(); }
            uint8_t s = IrEmitter::alloc_slot_from(fc);
            fc.var_slots[pn] = s; fc.var_defined.insert(pn); fc.var_types[pn] = TY_INT;
            params.push_back(ParamInfo{std::move(pn), TY_INT, -1, hd, dv}); ++pc;
            if (!S.match(Tok::Comma)) break;
        }
        S.match(Tok::Colon);
        S.func_params[fid] = params;
        S.ctx_stack.push_back(std::move(fc));
        for (uint8_t p = 0; p < pc && p < 7; ++p) {
            if (p == 0) E.emit(OP_MOV_RR, CompilerState::HW_VAR_REGS[0], 2);
            else        E.emit(OP_LOAD_MEM, CompilerState::HW_VAR_REGS[p], p);
        }
        Val body = expr();
        if (body.type == TY_FLOAT) E.emit(OP_XRET_VAL, E.as_xmm(body, 0));
        else E.emit(OP_RET_VAL, E.as_hw(body, 0));
        E.emit(OP_RET_VOID);
        S.ctx_stack.pop_back();
        return Val{0, true, static_cast<int64_t>(fslot), -1, TY_FN};
    }

    void compile_def(int owner_cls) {
        S.advance(); std::string fname(S.advance().text);
        size_t fid = S.funcs.size(); S.funcs.emplace_back();
        if (S.func_params.size() <= fid) S.func_params.resize(fid + 1);
        if (S.engine_ptr) S.engine_ptr->ensure_fn_slot(fid);

        FuncContext fc; fc.fn_id = fid; fc.self_cls = owner_cls;
        S.match(Tok::LParen); std::vector<ParamInfo> params; uint8_t pc = 0;
        while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) {
            if (S.match(Tok::Star) || S.match(Tok::Pow)) { if (S.peek().type == Tok::Ident) S.advance(); S.match(Tok::Comma); continue; }
            std::string pn(S.advance().text); int pcls = (!pc && owner_cls >= 0) ? owner_cls : -1; ValType pty = TY_INT;
            if (S.match(Tok::Colon)) {
                Token tt = S.advance();
                if (tt.type == Tok::FloatCast || tt.text == "float") pty = TY_FLOAT;
                else if (tt.type == Tok::StrCast) pty = TY_STR;
                else if (tt.text == "dict") pty = TY_DICT; else if (tt.text == "list") pty = TY_LIST;
                else if (tt.text == "set") pty = TY_SET; else if (tt.text == "bool") pty = TY_BOOL;
                else if (int ci = E.find_class(tt.text); ci >= 0) pcls = ci;
                if (S.match(Tok::LBracket)) { int d = 1; while (d > 0 && S.peek().type != Tok::Eof) { if (S.peek().type==Tok::LBracket) ++d; else if (S.peek().type==Tok::RBracket) --d; S.advance(); } }
            }
            bool hd = false; Val dv{};
            if (S.match(Tok::Assign)) {
                hd = true; bool neg = S.match(Tok::Minus); Token dt = S.advance();
                if (dt.type == Tok::IntLit) { int64_t v = neg ? -dt.val : dt.val; dv = Val{0,true,v,-1,TY_INT,v>=0&&v<=0x7FFFFFFFLL}; }
                else if (dt.type == Tok::FloatLit) { double d = std::bit_cast<double>(dt.val); if (neg) d=-d; dv = Val{0,true,std::bit_cast<int64_t>(d),-1,TY_FLOAT}; pty = TY_FLOAT; }
                else if (dt.type == Tok::True || dt.type == Tok::False) { dv = Val{0,true,dt.val,-1,TY_BOOL,true}; pty = TY_BOOL; }
                else if (dt.type == Tok::None) { dv = Val{0,true,0,-1,TY_NONE,true}; pty = TY_NONE; }
                else if (dt.type == Tok::StrLit) { E.intern_str(dt.text); dv = Val{1,true,static_cast<int64_t>(dt.text.size()),static_cast<int>(S.string_arena.size()-1),TY_STR}; pty = TY_STR; }
            }
            uint8_t s = IrEmitter::alloc_slot_from(fc);
            fc.var_slots[pn] = s; fc.var_defined.insert(pn); fc.var_types[pn] = pty;
            if (pcls >= 0) fc.var_cls[pn] = pcls;
            params.push_back(ParamInfo{std::move(pn), pty, pcls, hd, dv}); ++pc; S.match(Tok::Comma);
        }
        S.match(Tok::RParen);
        int rcls = -1; ValType rty = TY_INT; bool exp_ann = false;
        if (S.match(Tok::Arrow)) {
            exp_ann = true; Token rt = S.advance();
            if (rt.type == Tok::FloatCast || rt.text == "float") rty = TY_FLOAT;
            else if (rt.type == Tok::StrCast) rty = TY_STR; else if (rt.text == "dict") rty = TY_DICT;
            else if (rt.text == "list") rty = TY_LIST; else if (rt.text == "set") rty = TY_SET;
            else if (rt.text == "bool") rty = TY_BOOL; else rcls = E.find_class(rt.text);
            if (S.match(Tok::LBracket)) { int d = 1; while (d > 0 && S.peek().type != Tok::Eof) { if (S.peek().type==Tok::LBracket) ++d; else if (S.peek().type==Tok::RBracket) --d; S.advance(); } }
        }
        S.match(Tok::Colon); S.skip_newlines();
        S.func_params[fid] = params; int mslot = -1;
        if (owner_cls >= 0) {
            mslot = S.classes[owner_cls].find_method(fname);
            if (mslot >= 0) S.classes[owner_cls].methods[mslot] = {fname, fid, rcls, rty};
            else { mslot = static_cast<int>(S.classes[owner_cls].methods.size()); S.classes[owner_cls].methods.push_back({fname, fid, rcls, rty}); }
        } else { S.func_ids[fname] = fid; S.func_ret_cls[fname] = rcls; S.func_ret_type[fname] = rty; }

        E.pre_alloc_hot(fc, S.cur, false);
        S.ctx_stack.push_back(std::move(fc));
        for (uint8_t p = 0; p < pc && p < 7; ++p) {
            if (params[p].type == TY_FLOAT) {
                auto [xs, xr] = E.get_xmm_var(params[p].name);
                if (xr) E.emit(OP_XLOAD_MEM, xs, p); else { E.emit(OP_XLOAD_MEM, 0, p); E.emit(OP_XSTORE_MEM, xs, 0); }
            } else if (p == 0) {
                E.emit(OP_MOV_RR, CompilerState::HW_VAR_REGS[0], 2);
            } else {
                E.emit(OP_LOAD_MEM, CompilerState::HW_VAR_REGS[p], p);
            }
        }

        S.ctx().tail_fn_name = (owner_cls < 0) ? fname : "";
        for (const auto& prm : params) S.ctx().tail_param_names.push_back(prm.name);
        if (owner_cls < 0 && pc == 1 && params[0].type == TY_INT && rty == TY_INT) {
            size_t bend = E.find_block_end(S.cur); bool has_float = false, has_tail_add = false;
            for (size_t i = S.cur; i < bend; ++i) {
                Tok tt = S.toks[i].type;
                if (tt == Tok::FloatLit || tt == Tok::Slash || tt == Tok::FloatCast || tt == Tok::Try) { has_float = true; break; }
                if (tt == Tok::Return) {
                    size_t j = i + 1; int pd = 0; size_t lp = 0;
                    while (j < bend) {
                        Tok jt = S.toks[j].type; if (!pd && (jt==Tok::Newline||jt==Tok::Dedent||jt==Tok::Eof)) break;
                        if (jt==Tok::LParen||jt==Tok::LBracket||jt==Tok::LBrace) ++pd; else if (jt==Tok::RParen||jt==Tok::RBracket||jt==Tok::RBrace) --pd;
                        else if (!pd && jt == Tok::Plus) lp = j; ++j;
                    }
                    if (lp > i + 1 && lp + 3 < j && S.toks[lp+1].type == Tok::Ident && S.toks[lp+1].text == fname && S.toks[lp+2].type == Tok::LParen) {
                        size_t k = lp + 3; int apd = 1; bool hc = false;
                        while (k < j && apd > 0) { if (S.toks[k].type==Tok::LParen) ++apd; else if (S.toks[k].type==Tok::RParen) --apd; else if (apd==1&&S.toks[k].type==Tok::Comma) hc=true; ++k; }
                        if (!apd && k == j && !hc) has_tail_add = true;
                    }
                }
            }
            if (has_tail_add && !has_float) { uint8_t acc_s = E.alloc_hidden(); E.store_val(acc_s, Val{0,true,0}); S.ctx().tail_acc_slot = static_cast<int16_t>(acc_s); }
        }
        S.ctx().tail_loop_line = static_cast<uint32_t>(S.lines().size());

        compile_block();

        if (!exp_ann) {
            const auto& fl = S.funcs[fid].lines;
            for (size_t li = 0; li < fl.size(); ++li) {
                uint8_t op = fl[li].opcodes[0]; if (op == OP_XRET_VAL) { rty = TY_FLOAT; break; }
                if (op == OP_RET_VAL && li > 0) {
                    const auto& pr = fl[li - 1];
                    if (pr.opcodes[0] == OP_CALL_I64_1 || pr.opcodes[0] == OP_CALL_I64_2) {
                        uint64_t fa = (pr.opcodes[0] == OP_CALL_I64_1) ? pr.operands[2] : pr.operands[3];
                        if (fa==reinterpret_cast<uint64_t>(&gsl_bridge_str_cat)||fa==reinterpret_cast<uint64_t>(&alloc_str_bytes)||
                            fa==reinterpret_cast<uint64_t>(&gsl_bridge_i64_to_str)||fa==reinterpret_cast<uint64_t>(&gsl_bridge_f64_to_str)||
                            fa==reinterpret_cast<uint64_t>(&gsl_bridge_str8_to_str)||fa==reinterpret_cast<uint64_t>(&gsl_bridge_bool_to_str)) rty = TY_STR;
                        else if (fa==reinterpret_cast<uint64_t>(&gsl_bridge_alloc_list)) rty = TY_LIST;
                        else if (fa==reinterpret_cast<uint64_t>(&gsl_bridge_dict_alloc)) rty = TY_DICT;
                        else if (fa==reinterpret_cast<uint64_t>(&gsl_bridge_set_alloc))  rty = TY_SET;
                        else if (owner_cls >= 0 && fa==reinterpret_cast<uint64_t>(&gsl_bridge_alloc_obj)) rcls = owner_cls;
                    } else if (owner_cls >= 0 && (fname=="__add__"||fname=="__radd__"||fname=="__sub__"||fname=="__mul__"||fname=="__rmul__"||fname=="__neg__"||fname=="__pos__")) rcls = owner_cls;
                }
            }
            if (owner_cls >= 0 && mslot >= 0) { S.classes[owner_cls].methods[mslot].ret_cls = rcls; S.classes[owner_cls].methods[mslot].ret_type = rty; }
            else { S.func_ret_cls[fname] = rcls; S.func_ret_type[fname] = rty; }
        }
        E.emit(OP_RET_VOID);
        if (owner_cls < 0 && pc == 1 && params[0].type == TY_INT && rty == TY_INT) try_inline_self_ir(fid);
        S.ctx_stack.pop_back();
    }

    size_t ensure_native_mod(std::string_view n) {
        if (size_t* p = S.loaded_modules.find_ptr(n)) return *p;
        ModuleInfo mi; mi.name = std::string(n); mi.is_native = true;
        size_t i = S.modules.size(); S.modules.push_back(std::move(mi)); S.loaded_modules[n] = i; return i;
    }

    int load_user_mod(std::string_view mn, int rel_dots = 0) {
        if (size_t* p = S.loaded_modules.find_ptr(mn)) return static_cast<int>(*p);
        std::string rel_path(mn);
        for (char& ch : rel_path) if (ch == '.') ch = '/';
        std::string cur_base = (!S.pkg_dir_stack.empty()) ? S.pkg_dir_stack.back() : S.script_dir;

        std::string src, found_dir = cur_base;
        auto try_paths = [&](const std::string& base) -> bool {
            std::string cands[4] = {
                base + "/" + rel_path + ".gsl", base + "/" + rel_path + ".py",
                base + "/" + rel_path + "/__init__.gsl", base + "/" + rel_path + "/__init__.py"
            };
            for (int i = 0; i < 4; ++i) {
                if (FileReader::read_all(cands[i].c_str(), src)) {
                    found_dir = FileReader::extract_dir(cands[i]); return true;
                }
            }
            return false;
        };
        bool ok = try_paths(cur_base);
        if (!ok && rel_dots == 0) ok = try_paths(S.script_dir) || try_paths(S.script_dir + "/site-packages") || try_paths("site-packages") || try_paths(".");
        if (!ok) {
            if (S.ctx().try_depth > 0) {
                std::string msg = "No module named '" + std::string(mn) + "'";
                Val mv = StrFeature::literal(E, msg);
                E.call_c2(&gsl_bridge_exc_raise, Val{0,true,EXC_IMPORT}, mv, TY_INT);
                S.ctx().try_fail_jmps.back().push_back(E.emit(OP_JMP, 0));
            } else {
                E.warn("[Geemeth Warning] ModuleNotFoundError: No module named '" + std::string(mn) + "'");
            }
            return -1;
        }
        std::vector<Token> mtoks = Lexer(src, S.lex_arena).tokenize();
        size_t ifid = S.funcs.size(); S.funcs.emplace_back();
        if (S.func_params.size() <= ifid) S.func_params.resize(ifid + 1);
        if (S.engine_ptr) S.engine_ptr->ensure_fn_slot(ifid);
        int64_t* mctx = new int64_t[256](); S.module_frames.push_back(mctx);
        size_t midx = S.modules.size(); S.modules.emplace_back(); S.loaded_modules[mn] = midx;

        S.pkg_dir_stack.push_back(found_dir);
        auto st = std::move(S.toks); size_t sc = S.cur;
        auto sf = std::move(S.func_ids); auto src_c = std::move(S.func_ret_cls); auto srt = std::move(S.func_ret_type);
        S.toks = std::move(mtoks); S.cur = 0; S.func_ids.clear(); S.func_ret_cls.clear(); S.func_ret_type.clear();

        FuncContext mc; mc.fn_id = ifid; mc.var_slots["__name__"] = IrEmitter::alloc_slot_from(mc);
        mc.var_defined.insert("__name__"); mc.var_types["__name__"] = TY_STR8;
        E.pre_alloc_hot(mc, 0, true); S.ctx_stack.push_back(std::move(mc));
        E.store_val(S.ctx().var_slots["__name__"], Val{0, true, IrEmitter::pack_str8(mn), -1, TY_STR8});
        S.skip_newlines(); while (S.peek().type != Tok::Eof) { statement(); S.skip_newlines(); }
        S.ctx().var_slots.for_each([&](std::string_view vn, uint8_t vs) {
            ValType vt = S.ctx().var_types.count(vn) ? S.ctx().var_types.at(vn) : TY_INT;
            if (vt == TY_FLOAT && S.ctx().xmm_var_slots.count(vn)) { uint8_t xs = S.ctx().xmm_var_slots.at(vn); if (xs >= 6 && xs <= 15) E.emit(OP_XSTORE_MEM, vs, xs); }
            else if (IrEmitter::is_hw_slot(vs)) E.emit(OP_STORE_MEM, vs, IrEmitter::slot_to_hw(vs));
        });
        E.emit(OP_RET_VOID);

        ModuleInfo& mi = S.modules[midx]; mi.name = std::string(mn); mi.mod_ctx = mctx;
        mi.var_slots = std::move(S.ctx().var_slots); mi.var_types = std::move(S.ctx().var_types); mi.var_cls = std::move(S.ctx().var_cls);
        S.func_ids.for_each([&](std::string_view fn, size_t fid) { mi.funcs[fn] = fid; });
        for (int ci = 0; ci < static_cast<int>(S.classes.size()); ++ci) mi.classes[S.classes[ci].name] = ci;
        S.ctx_stack.pop_back(); S.pkg_dir_stack.pop_back();
        S.func_ids = std::move(sf); S.func_ret_cls = std::move(src_c); S.func_ret_type = std::move(srt);
        S.toks = std::move(st); S.cur = sc;
        if (S.engine_ptr) E.call_c2(&gsl_bridge_call_fn_ctx, Val{0,true,static_cast<int64_t>(S.engine_ptr->ensure_fn_slot(ifid))}, Val{0,true,reinterpret_cast<int64_t>(mctx)}, TY_INT);
        return static_cast<int>(midx);
    }

    void import_mod_var(const ModuleInfo& mi, std::string_view orig, std::string_view alias) {
        uint8_t vs = mi.var_slots.at(orig), ds = E.get_var(alias); S.ctx().var_defined.insert(alias);
        ValType vt = mi.var_types.count(orig) ? mi.var_types.at(orig) : TY_INT; S.ctx().var_types[alias] = vt;
        if (mi.var_cls.count(orig)) S.ctx().var_cls[alias] = mi.var_cls.at(orig);
        uint8_t ph = E.as_hw(Val{0, true, reinterpret_cast<int64_t>(mi.mod_ctx)}, 1);
        if (vt == TY_FLOAT) {
            auto [xs, xr] = E.get_xmm_var(alias); uint8_t dh = E.dst_hw(E.alloc_temp(), 0);
            E.emit(OP_LOAD_PTR_OFF, dh, ph, vs); E.emit(OP_GP2X, xr ? xs : 0, dh); if (!xr) E.emit(OP_XSTORE_MEM, xs, 0);
        } else { uint8_t dh = E.dst_hw(ds, 0); E.emit(OP_LOAD_PTR_OFF, dh, ph, vs); E.commit_dst(ds, dh); }
    }

    Val emit_method_call(Val obj, std::string_view obj_name, std::string_view mname, int ts) {
        std::vector<Val> args;
        while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) {
            if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::Assign) { S.advance(); S.advance(); }
            args.push_back(expr()); S.match(Tok::Comma);
        }
        S.match(Tok::RParen);
        if (obj.type == TY_LIST) return ListFeature::method(E, obj, obj_name, mname, args, ts);
        if (obj.type == TY_DICT) return DictFeature::method(E, obj, mname, args, ts);
        if (obj.type == TY_SET)  return SetFeature::method(E, obj, mname, args, ts);
        if (obj.type == TY_FILE) return FileFeature::method(E, obj, mname, args, ts);
        if (obj.type == TY_RE_MATCH) return ReFeature::method(E, obj, mname, args, ts);
        if (obj.type == TY_STR || obj.type == TY_STR8) return StrFeature::method(E, obj, mname, args, ts);
        if (obj.cls_idx < 0) { E.warn("[Geemeth Warning] AttributeError: object has no method '" + std::string(mname) + "'"); return Val{0, true, 0}; }
        int mi = S.classes[obj.cls_idx].find_method(mname);
        if (mi < 0) { E.warn("[Geemeth Warning] AttributeError: '" + S.classes[obj.cls_idx].name + "' has no method '" + std::string(mname) + "'"); return Val{0, true, 0}; }
        const auto& m = S.classes[obj.cls_idx].methods[mi];
        std::vector<Val> full{obj}; full.insert(full.end(), args.begin(), args.end());
        return emit_call_to_fid(m.func_id, full, {}, ts, false, m.ret_cls, m.ret_type);
    }

    virtual void statement() = 0;
    virtual uint32_t compile_cond_jump(bool jt, uint32_t tgt) = 0;
    virtual Val expr(int ts = -1, bool tx = false) = 0;
    virtual Val bit_or(int ts = -1, bool tx = false) = 0;
    virtual Val comparison(int ts = -1) = 0;
};

} // namespace Geemeth