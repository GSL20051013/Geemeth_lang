#pragma once
#include "../features/str.hpp"
#include "../features/list.hpp"
#include "../features/dict.hpp"
#include "../features/oop.hpp"
#include "../features/pfor.hpp"
#include "../features/builtins.hpp"
#include "../libs/all.hpp"
#include <climits>

namespace Geemeth {

extern "C" inline int64_t gsl_bridge_call_fn_ctx(int64_t fn_slot_addr, int64_t ctx_ptr) noexcept {
    auto* slot = reinterpret_cast<std::atomic<JITFunc>*>(fn_slot_addr);
    JITFunc fn = slot->load(std::memory_order_acquire);
    while (!fn) { cpu_pause(); fn = slot->load(std::memory_order_acquire); }
    return fn(reinterpret_cast<int64_t*>(ctx_ptr));
}

class Compiler {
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
                uint8_t op_self = S.next_call_no_live_temps ? OP_CALL_SELF_R1_0 : OP_CALL_SELF_R1;
                E.emit(op_self, FADV, 0, dh, E.as_hw(fa[0], 2));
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

    void try_inline_self_ir(size_t fid) {
        auto& lines = S.funcs[fid].lines;
        if (lines.size() < 4 || lines.size() > 32) return;

        int max_var_idx = -1;
        size_t call_pos = SIZE_MAX;
        for (size_t li = 0; li < lines.size(); ++li) {
            uint8_t op = lines[li].opcodes[0];
            const StencilEntry& st = STENCIL_TABLE[op];
            if (st.flags & SF_XMM) return;
            if (op == OP_LOAD_MEM || op == OP_STORE_MEM || op == OP_ADD_MEM_I8 || op == OP_LEA_FRAME) return;
            if (op == OP_CALL_SELF_R1_0 && call_pos == SIZE_MAX) call_pos = li;
            for (int r = 0; r < st.reloc_count; ++r) {
                const auto& rel = st.relocs[r];
                if (rel.kind >= PATCH_REX_R && rel.kind <= PATCH_OP_ADD_REG) {
                    uint64_t reg = lines[li].operands[rel.operand_idx];
                    for (int vi = 0; vi < 7; ++vi) {
                        if (reg == CompilerState::HW_VAR_REGS[vi] && vi > max_var_idx) max_var_idx = vi;
                    }
                }
            }
        }
        if (call_pos == SIZE_MAX || max_var_idx < 0) return;
        int shift = max_var_idx + 1;
        if (shift + max_var_idx >= 7) return; // ensure enough unused callee-saved regs (R12..RDI)

        // Snapshot original IR (excluding trailing OP_RET_VOID)
        size_t orig_len = (lines.back().opcodes[0] == OP_RET_VOID) ? (lines.size() - 1) : lines.size();
        if (call_pos >= orig_len) return;
        std::vector<BytecodeLine> orig(lines.begin(), lines.begin() + orig_len);

        uint64_t dh_dst  = orig[call_pos].operands[2];
        uint64_t hw_arg0 = orig[call_pos].operands[3];

        auto remap_var_reg = [&](uint64_t reg) noexcept -> uint64_t {
            for (int vi = 0; vi <= max_var_idx; ++vi) {
                if (reg == CompilerState::HW_VAR_REGS[vi]) return CompilerState::HW_VAR_REGS[vi + shift];
            }
            return reg;
        };

        std::vector<BytecodeLine> clone;
        clone.reserve(orig.size() + 4);
        std::vector<size_t> orig_to_clone(orig_len + 1, 0);
        std::vector<std::pair<size_t, size_t>> ret_jmps;

        for (size_t i = 0; i < orig_len; ++i) {
            orig_to_clone[i] = clone.size();
            BytecodeLine bl = orig[i];
            uint8_t op = bl.opcodes[0];

            if (op == OP_RET_VAL) {
                uint64_t r_ret = remap_var_reg(bl.operands[0]);
                if (r_ret != dh_dst) {
                    BytecodeLine mv{}; mv.op_count = 1; mv.opcodes[0] = OP_MOV_RR;
                    mv.operands[0] = dh_dst; mv.operands[1] = r_ret;
                    clone.push_back(mv);
                }
                BytecodeLine jp{}; jp.op_count = 1; jp.opcodes[0] = OP_JMP;
                ret_jmps.push_back({clone.size(), 0});
                clone.push_back(jp);
                continue;
            }
            if (op == OP_RET_VOID) {
                BytecodeLine jp{}; jp.op_count = 1; jp.opcodes[0] = OP_JMP;
                ret_jmps.push_back({clone.size(), 0});
                clone.push_back(jp);
                continue;
            }

            if (i == 0 && op == OP_MOV_RR) {
                bl.operands[0] = remap_var_reg(bl.operands[0]);
                bl.operands[1] = hw_arg0;
                clone.push_back(bl);
                continue;
            }

            const StencilEntry& st = STENCIL_TABLE[op];
            bool remapped[5] = {};
            for (int r = 0; r < st.reloc_count; ++r) {
                const auto& rel = st.relocs[r];
                if (rel.kind >= PATCH_REX_R && rel.kind <= PATCH_OP_ADD_REG && !remapped[rel.operand_idx]) {
                    bl.operands[rel.operand_idx] = remap_var_reg(bl.operands[rel.operand_idx]);
                    remapped[rel.operand_idx] = true;
                }
            }
            clone.push_back(bl);
        }
        orig_to_clone[orig_len] = clone.size();

        size_t clone_base = call_pos;
        size_t after_clone = clone_base + clone.size();

        // Patch internal clone jumps
        for (size_t ci = 0; ci < clone.size(); ++ci) {
            uint8_t op = clone[ci].opcodes[0];
            const StencilEntry& st = STENCIL_TABLE[op];
            for (int r = 0; r < st.reloc_count; ++r) {
                if (st.relocs[r].kind == PATCH_REL32_JMP) {
                    bool is_ret_j = false;
                    for (const auto& rj : ret_jmps) if (rj.first == ci) { is_ret_j = true; break; }
                    if (is_ret_j) {
                        clone[ci].operands[st.relocs[r].operand_idx] = after_clone;
                    } else {
                        size_t ot = static_cast<size_t>(clone[ci].operands[st.relocs[r].operand_idx]);
                        size_t mapped = (ot <= orig_len) ? (clone_base + orig_to_clone[ot]) : after_clone;
                        clone[ci].operands[st.relocs[r].operand_idx] = mapped;
                    }
                    break;
                }
            }
        }

        // Shift outer jumps targeting > call_pos by delta
        int64_t delta = static_cast<int64_t>(clone.size()) - 1;
        for (size_t li = 0; li < lines.size(); ++li) {
            if (li == call_pos) continue;
            uint8_t op = lines[li].opcodes[0];
            const StencilEntry& st = STENCIL_TABLE[op];
            for (int r = 0; r < st.reloc_count; ++r) {
                if (st.relocs[r].kind == PATCH_REL32_JMP) {
                    uint64_t& tgt = lines[li].operands[st.relocs[r].operand_idx];
                    if (tgt > call_pos) tgt = static_cast<uint64_t>(static_cast<int64_t>(tgt) + delta);
                    break;
                }
            }
        }

        // Splice clone in place of lines[call_pos]
        lines.erase(lines.begin() + call_pos);
        lines.insert(lines.begin() + call_pos, clone.begin(), clone.end());
        for (uint32_t i = 0; i < static_cast<uint32_t>(lines.size()); ++i) lines[i].line_id = i;
    }

    void compile_def(int owner_cls) {
        S.advance(); std::string fname(S.advance().text);
        size_t fid = S.funcs.size(); S.funcs.emplace_back();
        if (S.func_params.size() <= fid) S.func_params.resize(fid + 1);
        if (S.engine_ptr) S.engine_ptr->ensure_fn_slot(fid);

        FuncContext fc; fc.fn_id = fid; fc.self_cls = owner_cls;
        S.match(Tok::LParen); std::vector<ParamInfo> params; uint8_t pc = 0;
        while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) {
            std::string pn(S.advance().text); int pcls = (!pc && owner_cls >= 0) ? owner_cls : -1; ValType pty = TY_INT;
            if (S.match(Tok::Colon)) {
                Token tt = S.advance();
                if (tt.type == Tok::FloatCast || tt.text == "float") pty = TY_FLOAT;
                else if (tt.type == Tok::StrCast) pty = TY_STR;
                else if (tt.text == "dict") pty = TY_DICT; else if (tt.text == "list") pty = TY_LIST; else if (tt.text == "bool") pty = TY_BOOL;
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
            else if (rt.text == "list") rty = TY_LIST; else if (rt.text == "bool") rty = TY_BOOL; else rcls = E.find_class(rt.text);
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
            size_t bend = E.find_block_end(S.cur);
            bool has_float = false, has_tail_add = false;
            for (size_t i = S.cur; i < bend; ++i) {
                Tok tt = S.toks[i].type;
                if (tt == Tok::FloatLit || tt == Tok::Slash || tt == Tok::FloatCast) { has_float = true; break; }
                if (tt == Tok::Return) {
                    size_t j = i + 1; int pd = 0; size_t last_plus = 0;
                    while (j < bend) {
                        Tok jt = S.toks[j].type;
                        if (!pd && (jt == Tok::Newline || jt == Tok::Dedent || jt == Tok::Eof)) break;
                        if (jt == Tok::LParen || jt == Tok::LBracket || jt == Tok::LBrace) ++pd;
                        else if (jt == Tok::RParen || jt == Tok::RBracket || jt == Tok::RBrace) --pd;
                        else if (!pd && jt == Tok::Plus) last_plus = j;
                        ++j;
                    }
                    if (last_plus > i + 1 && last_plus + 3 < j &&
                        S.toks[last_plus + 1].type == Tok::Ident && S.toks[last_plus + 1].text == fname &&
                        S.toks[last_plus + 2].type == Tok::LParen) {
                        size_t k = last_plus + 3; int apd = 1; bool has_comma = false;
                        while (k < j && apd > 0) {
                            if (S.toks[k].type == Tok::LParen) ++apd;
                            else if (S.toks[k].type == Tok::RParen) --apd;
                            else if (apd == 1 && S.toks[k].type == Tok::Comma) has_comma = true;
                            ++k;
                        }
                        if (!apd && k == j && !has_comma) has_tail_add = true;
                    }
                }
            }
            if (has_tail_add && !has_float) {
                uint8_t acc_s = E.alloc_hidden();
                E.store_val(acc_s, Val{0, true, 0});
                S.ctx().tail_acc_slot = static_cast<int16_t>(acc_s);
            }
        }
        S.ctx().tail_loop_line = static_cast<uint32_t>(S.lines().size());

        compile_block();

        if (!exp_ann) {
            const auto& fl = S.funcs[fid].lines;
            for (size_t li = 0; li < fl.size(); ++li) {
                uint8_t op = fl[li].opcodes[0];
                if (op == OP_XRET_VAL) { rty = TY_FLOAT; break; }
                if (op == OP_RET_VAL && li > 0) {
                    const auto& pr = fl[li - 1];
                    if (pr.opcodes[0] == OP_CALL_I64_1 || pr.opcodes[0] == OP_CALL_I64_2) {
                        uint64_t fa = (pr.opcodes[0] == OP_CALL_I64_1) ? pr.operands[2] : pr.operands[3];
                        if (fa == reinterpret_cast<uint64_t>(&gsl_bridge_str_cat) || fa == reinterpret_cast<uint64_t>(&alloc_str_bytes) ||
                            fa == reinterpret_cast<uint64_t>(&gsl_bridge_i64_to_str) || fa == reinterpret_cast<uint64_t>(&gsl_bridge_f64_to_str) ||
                            fa == reinterpret_cast<uint64_t>(&gsl_bridge_str8_to_str) || fa == reinterpret_cast<uint64_t>(&gsl_bridge_bool_to_str)) rty = TY_STR;
                        else if (fa == reinterpret_cast<uint64_t>(&gsl_bridge_alloc_list)) rty = TY_LIST;
                        else if (fa == reinterpret_cast<uint64_t>(&gsl_bridge_dict_alloc)) rty = TY_DICT;
                        else if (owner_cls >= 0 && fa == reinterpret_cast<uint64_t>(&gsl_bridge_alloc_obj)) rcls = owner_cls;
                    } else if (owner_cls >= 0 && (fname=="__add__"||fname=="__radd__"||fname=="__sub__"||fname=="__mul__"||fname=="__rmul__"||fname=="__neg__"||fname=="__pos__")) rcls = owner_cls;
                }
            }
            if (owner_cls >= 0 && mslot >= 0) { S.classes[owner_cls].methods[mslot].ret_cls = rcls; S.classes[owner_cls].methods[mslot].ret_type = rty; }
            else { S.func_ret_cls[fname] = rcls; S.func_ret_type[fname] = rty; }
        }
        E.emit(OP_RET_VOID);
        if (owner_cls < 0 && pc == 1 && params[0].type == TY_INT && rty == TY_INT) {
            try_inline_self_ir(fid);
        }
        S.ctx_stack.pop_back();
    }

    size_t ensure_native_mod(std::string_view n) {
        if (size_t* p = S.loaded_modules.find_ptr(n)) return *p;
        ModuleInfo mi; mi.name = std::string(n); mi.is_native = true;
        size_t i = S.modules.size(); S.modules.push_back(std::move(mi)); S.loaded_modules[n] = i; return i;
    }

    int load_user_mod(std::string_view mn) {
        if (size_t* p = S.loaded_modules.find_ptr(mn)) return static_cast<int>(*p);
        std::string ms(mn), src;
        if (!FileReader::read_all((S.script_dir + "/" + ms + ".gsl").c_str(), src) && !FileReader::read_all((ms + ".gsl").c_str(), src)) {
            E.warn("[Geemeth Warning] ModuleNotFoundError: No module named '" + ms + "'"); return -1;
        }
        std::vector<Token> mtoks = Lexer(src, S.lex_arena).tokenize();
        size_t ifid = S.funcs.size(); S.funcs.emplace_back();
        if (S.func_params.size() <= ifid) S.func_params.resize(ifid + 1);
        if (S.engine_ptr) S.engine_ptr->ensure_fn_slot(ifid);
        int64_t* mctx = new int64_t[256](); S.module_frames.push_back(mctx);
        size_t midx = S.modules.size(); S.modules.emplace_back(); S.loaded_modules[mn] = midx;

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

        ModuleInfo& mi = S.modules[midx]; mi.name = std::move(ms); mi.mod_ctx = mctx;
        mi.var_slots = std::move(S.ctx().var_slots); mi.var_types = std::move(S.ctx().var_types); mi.var_cls = std::move(S.ctx().var_cls);
        S.func_ids.for_each([&](std::string_view fn, size_t fid) { mi.funcs[fn] = fid; });
        for (int ci = 0; ci < static_cast<int>(S.classes.size()); ++ci) mi.classes[S.classes[ci].name] = ci;
        S.ctx_stack.pop_back(); S.func_ids = std::move(sf); S.func_ret_cls = std::move(src_c); S.func_ret_type = std::move(srt);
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
        if (obj.type == TY_STR || obj.type == TY_STR8) return StrFeature::method(E, obj, mname, args, ts);
        if (obj.cls_idx < 0) { E.warn("[Geemeth Warning] AttributeError: object has no method '" + std::string(mname) + "'"); return Val{0, true, 0}; }
        int mi = S.classes[obj.cls_idx].find_method(mname);
        if (mi < 0) { E.warn("[Geemeth Warning] AttributeError: '" + S.classes[obj.cls_idx].name + "' has no method '" + std::string(mname) + "'"); return Val{0, true, 0}; }
        const auto& m = S.classes[obj.cls_idx].methods[mi];
        std::vector<Val> full{obj}; full.insert(full.end(), args.begin(), args.end());
        return emit_call_to_fid(m.func_id, full, {}, ts, false, m.ret_cls, m.ret_type);
    }

    void statement() {
        E.reset_temps(); S.skip_newlines(); Tok t = S.peek().type;
        if (t == Tok::Class)  { OopFeature::compile_class(E); return; }
        if (t == Tok::Def)    { compile_def(-1); return; }
        if (S.match(Tok::Import)) {
            do {
                std::string_view mn = S.advance().text, al = mn; if (S.match(Tok::As)) al = S.advance().text;
                if (NativeLibRegistry::find(mn)) S.module_aliases[al] = ensure_native_mod(mn);
                else if (int mi = load_user_mod(mn); mi >= 0) S.module_aliases[al] = static_cast<size_t>(mi);
            } while (S.match(Tok::Comma));
            return;
        }
        if (S.match(Tok::From)) {
            std::string_view mn = S.advance().text; S.match(Tok::Import);
            int mi_i = NativeLibRegistry::find(mn) ? static_cast<int>(ensure_native_mod(mn)) : load_user_mod(mn);
            if (S.match(Tok::Star)) {
                if (mi_i >= 0) {
                    const auto& mi = S.modules[mi_i];
                    if (mi.is_native) {
                        if (auto* nl = NativeLibRegistry::find(mn))
                            for (size_t i = 0; i < nl->sym_count; ++i) S.imported_symbols[nl->syms[i]] = {static_cast<size_t>(mi_i), std::string(nl->syms[i])};
                    } else {
                        mi.funcs.for_each([&](std::string_view fn, size_t fid) { S.func_ids[fn] = fid; });
                        mi.classes.for_each([&](std::string_view cn, int ci) { S.class_aliases[cn] = ci; });
                        mi.var_slots.for_each([&](std::string_view vn, uint8_t) { if (vn != "__name__") import_mod_var(mi, vn, vn); });
                    }
                }
                return;
            }
            do {
                std::string_view sym = S.advance().text, al = sym; if (S.match(Tok::As)) al = S.advance().text;
                if (mi_i >= 0) {
                    const auto& mi = S.modules[mi_i];
                    if (mi.is_native) S.imported_symbols[al] = {static_cast<size_t>(mi_i), std::string(sym)};
                    else if (mi.funcs.count(sym)) S.func_ids[al] = mi.funcs.at(sym);
                    else if (mi.classes.count(sym)) S.class_aliases[al] = mi.classes.at(sym);
                    else if (mi.var_slots.count(sym)) import_mod_var(mi, sym, al);
                }
            } while (S.match(Tok::Comma));
            return;
        }
        if (S.match(Tok::Return)) {
            if (S.peek().type == Tok::Newline || S.peek().type == Tok::Dedent || S.peek().type == Tok::Eof) { E.emit(OP_RET_VOID); return; }

            if (S.ctx().tail_acc_slot < 0 && !S.ctx().tail_fn_name.empty() &&
                S.peek().type == Tok::Ident && S.peek().text == S.ctx().tail_fn_name && S.peek(1).type == Tok::LParen) {
                size_t k = S.cur + 2; int pd = 1; bool has_kw = false;
                while (k < S.toks.size() && pd > 0) {
                    if (S.toks[k].type == Tok::LParen) ++pd;
                    else if (S.toks[k].type == Tok::RParen) --pd;
                    else if (pd == 1 && S.toks[k].type == Tok::Assign) has_kw = true;
                    ++k;
                }
                if (!pd && !has_kw && k < S.toks.size() &&
                    (S.toks[k].type == Tok::Newline || S.toks[k].type == Tok::Dedent || S.toks[k].type == Tok::Eof)) {
                    S.advance(); S.advance();
                    std::vector<Val> args;
                    while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) { args.push_back(expr()); S.match(Tok::Comma); }
                    S.match(Tok::RParen);
                    if (args.size() == S.ctx().tail_param_names.size()) {
                        std::vector<uint8_t> ts(args.size());
                        for (size_t i = 0; i < args.size(); ++i) {
                            if (args[i].type == TY_FLOAT) { ts[i] = E.alloc_xtemp(); E.store_xmm(ts[i], true, args[i]); }
                            else { ts[i] = E.alloc_hidden(); E.store_val(ts[i], args[i]); }
                        }
                        for (size_t i = 0; i < args.size(); ++i) {
                            const auto& pn = S.ctx().tail_param_names[i];
                            if (args[i].type == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(pn); E.store_xmm(xs, xr, Val{ts[i],false,0,-1,TY_FLOAT,false,true}); }
                            else { E.store_val(E.get_var(pn), Val{ts[i],false,0}); E.free_hidden(ts[i]); }
                        }
                        E.emit(OP_JMP, S.ctx().tail_loop_line);
                        return;
                    }
                }
            }

            if (S.ctx().tail_acc_slot >= 0) {
                size_t j = S.cur; int pd = 0; size_t last_plus = 0;
                while (j < S.toks.size()) {
                    Tok jt = S.toks[j].type;
                    if (!pd && (jt == Tok::Newline || jt == Tok::Dedent || jt == Tok::Eof)) break;
                    if (jt == Tok::LParen || jt == Tok::LBracket || jt == Tok::LBrace) ++pd;
                    else if (jt == Tok::RParen || jt == Tok::RBracket || jt == Tok::RBrace) --pd;
                    else if (!pd && jt == Tok::Plus) last_plus = j;
                    ++j;
                }
                if (last_plus > S.cur && last_plus + 3 < j &&
                    S.toks[last_plus + 1].type == Tok::Ident && S.toks[last_plus + 1].text == S.ctx().tail_fn_name &&
                    S.toks[last_plus + 2].type == Tok::LParen) {
                    size_t k = last_plus + 3; int apd = 1; bool has_comma = false;
                    while (k < j && apd > 0) {
                        if (S.toks[k].type == Tok::LParen) ++apd;
                        else if (S.toks[k].type == Tok::RParen) --apd;
                        else if (apd == 1 && S.toks[k].type == Tok::Comma) has_comma = true;
                        ++k;
                    }
                    if (!apd && k == j && !has_comma) {
                        Token saved_tok = S.toks[last_plus];
                        S.toks[last_plus].type = Tok::Newline;
                        Val lhs = expr();
                        S.toks[last_plus] = saved_tok;
                        S.advance(); S.advance(); S.advance();
                        Val arg = expr();
                        S.match(Tok::RParen);

                        uint8_t acc_s = static_cast<uint8_t>(S.ctx().tail_acc_slot);
                        uint8_t ah = E.as_hw(Val{acc_s, false, 0}, 0);
                        E.emit(OP_ADD_RR, ah, E.as_hw(lhs, 1));
                        E.commit_dst(acc_s, ah);
                        E.store_val(E.get_var(S.ctx().tail_param_names[0]), arg);
                        E.emit(OP_JMP, S.ctx().tail_loop_line);
                        return;
                    }
                }
            }

            Val r = expr();
            if (S.match(Tok::Comma)) {
                std::vector<Val> els{r}; do { els.push_back(expr()); } while (S.match(Tok::Comma));
                E.emit(OP_RET_VAL, E.as_hw(ListFeature::build_from_vals(E, els), 0)); return;
            }
            if (S.ctx().tail_acc_slot >= 0) {
                uint8_t ah = E.as_hw(Val{static_cast<uint8_t>(S.ctx().tail_acc_slot), false, 0}, 1);
                if (r.is_const && !r.imm) { E.emit(OP_RET_VAL, ah); return; }
                uint8_t rh = E.as_hw(r, 0);
                E.emit(OP_ADD3_RR, 0, rh, ah);
                E.emit(OP_RET_VAL, 0);
                return;
            }
            if (r.type == TY_FLOAT) E.emit(OP_XRET_VAL, E.as_xmm(r, 0)); else E.emit(OP_RET_VAL, E.as_hw(r, 0));
            return;
        }
        if (S.match(Tok::Pass)) return;
        if (S.match(Tok::Break))    { S.ctx().break_stack.push_back(E.emit(OP_JMP, 0)); return; }
        if (S.match(Tok::Continue)) { S.ctx().continue_stack.push_back(E.emit(OP_JMP, 0)); return; }
        if (S.match(Tok::Print))    { BuiltinsFeature::compile_print(E); return; }

        if (S.match(Tok::While)) {
            if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::Lt && S.peek(2).type == Tok::Len &&
                S.peek(3).type == Tok::LParen && S.peek(4).type == Tok::Ident && S.peek(5).type == Tok::RParen &&
                S.peek(6).type == Tok::Colon) {
                std::string lvar(S.peek().text), aname(S.peek(4).text);
                bool is_list = S.ctx().var_defined.count(aname) && S.ctx().var_types.count(aname) && S.ctx().var_types.at(aname) == TY_LIST;
                size_t be = E.find_block_end(S.cur + 7);
                bool safe_arr = is_list, safe_lv = S.ctx().var_defined.count(lvar) && (!S.ctx().var_types.count(lvar) || S.ctx().var_types.at(lvar) == TY_INT);
                if (safe_arr) {
                    for (size_t k = S.cur + 7; k + 1 < be; ++k) {
                        if (S.toks[k].type == Tok::Ident && S.toks[k].text == aname) {
                            Tok nt = S.toks[k + 1].type;
                            if (nt == Tok::Assign) { safe_arr = false; break; }
                            if (nt == Tok::Dot && k + 2 < be) {
                                std::string_view m = S.toks[k + 2].text;
                                if (m=="append"||m=="pop"||m=="clear"||m=="extend"||m=="insert"||m=="remove") { safe_arr = false; break; }
                            }
                        }
                        if (S.toks[k].type == Tok::Ident && S.toks[k].text == lvar) {
                            if (S.toks[k + 1].type == Tok::MinusAssign || S.toks[k + 1].type == Tok::Assign) safe_lv = false;
                        }
                    }
                }
                if (safe_arr) {
                    S.cur += 7;
                    uint8_t lv = E.get_var(lvar), hlen = E.alloc_hidden(), lh = E.dst_hw(hlen, 0);
                    E.emit(OP_LEN_ARR, lh, E.as_hw(Val{E.get_var(aname), false, 0}, 1));
                    E.commit_dst(hlen, lh);
                    uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{lv,false,0}, 0), E.as_hw(Val{hlen,false,0}, 1), 0);
                    uint32_t lb = static_cast<uint32_t>(S.lines().size());
                    if (safe_lv && S.ctx().slot_u31[lv]) S.ctx().bounded_arr_var[lvar] = aname;
                    size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
                    compile_block(); S.ctx().bounded_arr_var.erase(lvar);
                    uint32_t ct = static_cast<uint32_t>(S.lines().size());
                    while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
                    E.emit(OP_CMP_JL, E.as_hw(Val{lv,false,0}, 0), E.as_hw(Val{hlen,false,0}, 1), lb);
                    uint32_t el = static_cast<uint32_t>(S.lines().size()); E.patch_jmp(eg, el);
                    while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
                    E.free_hidden(hlen);
                    return;
                }
            }
            size_t cp = S.cur; uint32_t eg = compile_cond_jump(false, 0); S.match(Tok::Colon);
            E.invalidate_u31(S.cur);
            uint32_t lb = static_cast<uint32_t>(S.lines().size());
            size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
            compile_block();
            uint32_t ct = static_cast<uint32_t>(S.lines().size());
            while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
            size_t ab = S.cur; E.reset_temps(); S.cur = cp; compile_cond_jump(true, lb); S.cur = ab;
            uint32_t el = static_cast<uint32_t>(S.lines().size()); E.patch_jmp(eg, el);
            while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
            return;
        }

        if (t == Tok::For || t == Tok::PFor) {
            bool epf = (S.advance().type == Tok::PFor); std::string vn(S.advance().text);
            if (S.match(Tok::Comma)) {
                std::string valn(S.advance().text);
                uint8_t ridx = E.get_var(vn), rval = E.get_var(valn);
                S.ctx().var_defined.insert(vn); S.ctx().var_defined.insert(valn); S.ctx().var_types[vn] = TY_INT;
                S.match(Tok::In); if (S.peek().type == Tok::Ident && S.peek().text == "enumerate") { S.advance(); S.match(Tok::LParen); }
                Val iv = expr(); std::string iname = S.last_expr_ident; if (S.peek().type == Tok::RParen) S.advance(); S.match(Tok::Colon);
                ValType ety = TY_INT; int ecls = -1;
                if (iv.type == TY_STR)       { iv = E.call_c1(&gsl_bridge_str_chars, iv, TY_LIST); ety = TY_STR8; }
                else if (iv.type == TY_STR8) { iv = E.call_c1(&gsl_bridge_str8_chars, iv, TY_LIST); ety = TY_STR8; }
                else if (!iname.empty()) { if (auto* p = S.ctx().list_elem_types.find_ptr(iname)) ety = *p; if (auto* p = S.ctx().list_elem_cls.find_ptr(iname)) ecls = *p; }
                S.ctx().var_types[valn] = ety; if (ecls >= 0) S.ctx().var_cls[valn] = ecls;
                uint8_t as = E.alloc_hidden(), ls = E.alloc_hidden();
                E.store_val(as, iv); E.store_val(ridx, Val{0, true, 0});
                uint8_t lh = E.dst_hw(ls, 0); E.emit(OP_LEN_ARR, lh, E.as_hw(Val{as,false,0}, 1)); E.commit_dst(ls, lh);
                uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{ridx,false,0}, 0), E.as_hw(Val{ls,false,0}, 1), 0);
                uint32_t lb = static_cast<uint32_t>(S.lines().size());
                uint8_t vh = E.dst_hw(rval, 0); E.emit(OP_ARR_GET, vh, E.as_hw(Val{as,false,0}, 0), E.as_hw(Val{ridx,false,0}, 1));
                if (ety == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(valn); E.emit(OP_GP2X, xr ? xs : 0, vh); if (!xr) E.emit(OP_XSTORE_MEM, xs, 0); }
                else E.commit_dst(rval, vh);
                size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
                compile_block();
                uint32_t ct = static_cast<uint32_t>(S.lines().size());
                while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
                if (IrEmitter::is_hw_slot(ridx)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(ridx), 1); else E.emit(OP_ADD_MEM_I8, ridx, 1);
                E.emit(OP_CMP_JL, E.as_hw(Val{ridx,false,0}, 0), E.as_hw(Val{ls,false,0}, 1), lb);
                uint32_t el = static_cast<uint32_t>(S.lines().size()); E.patch_jmp(eg, el);
                while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
                E.free_hidden(ls); E.free_hidden(as); return;
            }
            uint8_t rv = E.get_var(vn); S.ctx().var_defined.insert(vn); S.match(Tok::In);
            if (S.match(Tok::Range)) {
                S.match(Tok::LParen); S.last_len_ident.clear();
                Val e1 = expr(), st{0,true,0,-1,TY_INT,true}, sp, step{0,true,1,-1,TY_INT,true}; std::string sarr;
                if (S.match(Tok::Comma)) { st = e1; S.last_len_ident.clear(); sp = expr(); sarr = S.last_len_ident; if (S.match(Tok::Comma)) step = expr(); }
                else { sp = e1; sarr = S.last_len_ident; }
                S.match(Tok::RParen); S.match(Tok::Colon); S.ctx().var_types[vn] = TY_INT;
                bool s1 = (step.is_const && step.imm == 1), u31 = st.u31 && sp.u31 && s1;
                if (s1 && (epf || !(st.is_const && sp.is_const && (sp.imm - st.imm) < 4096))) {
                    std::vector<std::string> caps, reds; size_t be = 0;
                    if (PForFeature::analyze(E, S.cur, vn, epf, caps, reds, be)) { PForFeature::compile_worker(E, S.cur, vn, u31, st, sp, caps, reds); return; }
                }
                E.store_val(rv, st); E.invalidate_u31(S.cur, vn); S.ctx().slot_u31[rv] = u31;
                if (s1 && !sarr.empty() && st.is_const && !st.imm) S.ctx().bounded_arr_var[vn] = sarr;
                bool neg = step.is_const && step.imm < 0, cstop = sp.is_const && sp.imm >= INT32_MIN && sp.imm <= INT32_MAX;
                uint8_t sps = 0, sts = 0; uint32_t eg = 0;
                if (cstop) eg = E.emit(neg ? OP_CMP_RI_JLE : OP_CMP_RI_JGE, E.as_hw(Val{rv,false,0}, 0), static_cast<uint32_t>(static_cast<int32_t>(sp.imm)), 0);
                else { sps = E.alloc_hidden(); E.store_val(sps, sp); eg = E.emit(neg ? OP_CMP_JLE : OP_CMP_JGE, E.as_hw(Val{rv,false,0}, 0), E.as_hw(Val{sps,false,0}, 1), 0); }
                if (!step.is_const) { sts = E.alloc_hidden(); E.store_val(sts, step); }
                uint32_t lb = static_cast<uint32_t>(S.lines().size());
                size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
                compile_block(); S.ctx().bounded_arr_var.erase(vn);
                uint32_t ct = static_cast<uint32_t>(S.lines().size());
                while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
                if (step.is_const && step.imm >= -128 && step.imm <= 127) {
                    if (IrEmitter::is_hw_slot(rv)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(rv), static_cast<uint8_t>(static_cast<int8_t>(step.imm)));
                    else E.emit(OP_ADD_MEM_I8, rv, static_cast<uint8_t>(static_cast<int8_t>(step.imm)));
                } else { uint8_t dh = E.as_hw(Val{rv,false,0}, 0); E.emit(OP_ADD_RR, dh, step.is_const ? E.as_hw(step, 1) : E.as_hw(Val{sts,false,0}, 1)); E.commit_dst(rv, dh); }
                if (cstop) E.emit(neg ? OP_CMP_RI_JG : OP_CMP_RI_JL, E.as_hw(Val{rv,false,0}, 0), static_cast<uint32_t>(static_cast<int32_t>(sp.imm)), lb);
                else { E.emit(neg ? OP_CMP_JG : OP_CMP_JL, E.as_hw(Val{rv,false,0}, 0), E.as_hw(Val{sps,false,0}, 1), lb); E.free_hidden(sps); }
                if (!step.is_const) E.free_hidden(sts);
                uint32_t el = static_cast<uint32_t>(S.lines().size()); E.patch_jmp(eg, el);
                while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
                return;
            }
            Val iv = expr(); std::string iname = S.last_expr_ident; S.match(Tok::Colon);
            ValType ety = TY_INT; int ecls = -1;
            if (iv.type == TY_DICT)      { iv = E.call_c1(&gsl_bridge_dict_keys, iv, TY_LIST); if (!iname.empty()) if (auto* p = S.ctx().dict_key_types.find_ptr(iname)) ety = *p; }
            else if (iv.type == TY_STR)  { iv = E.call_c1(&gsl_bridge_str_chars, iv, TY_LIST); ety = TY_STR8; }
            else if (iv.type == TY_STR8) { iv = E.call_c1(&gsl_bridge_str8_chars, iv, TY_LIST); ety = TY_STR8; }
            else if (!iname.empty()) { if (auto* p = S.ctx().list_elem_types.find_ptr(iname)) ety = *p; if (auto* p = S.ctx().list_elem_cls.find_ptr(iname)) ecls = *p; }
            S.ctx().var_types[vn] = ety; if (ecls >= 0) S.ctx().var_cls[vn] = ecls;
            uint8_t as = E.alloc_hidden(), is = E.alloc_hidden(), ls = E.alloc_hidden();
            E.store_val(as, iv); E.store_val(is, Val{0, true, 0});
            uint8_t lh = E.dst_hw(ls, 0); E.emit(OP_LEN_ARR, lh, E.as_hw(Val{as,false,0}, 1)); E.commit_dst(ls, lh);
            uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{is,false,0}, 0), E.as_hw(Val{ls,false,0}, 1), 0);
            uint32_t lb = static_cast<uint32_t>(S.lines().size());
            uint8_t vh = E.dst_hw(rv, 0); E.emit(OP_ARR_GET, vh, E.as_hw(Val{as,false,0}, 0), E.as_hw(Val{is,false,0}, 1));
            if (ety == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(vn); E.emit(OP_GP2X, xr ? xs : 0, vh); if (!xr) E.emit(OP_XSTORE_MEM, xs, 0); }
            else E.commit_dst(rv, vh);
            E.invalidate_u31(S.cur, vn); S.ctx().slot_u31[rv] = false;
            size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
            compile_block();
            uint32_t ct = static_cast<uint32_t>(S.lines().size());
            while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
            if (IrEmitter::is_hw_slot(is)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(is), 1); else E.emit(OP_ADD_MEM_I8, is, 1);
            E.emit(OP_CMP_JL, E.as_hw(Val{is,false,0}, 0), E.as_hw(Val{ls,false,0}, 1), lb);
            uint32_t el = static_cast<uint32_t>(S.lines().size()); E.patch_jmp(eg, el);
            while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
            E.free_hidden(ls); E.free_hidden(is); E.free_hidden(as); return;
        }

        if (S.match(Tok::If)) {
            std::vector<uint32_t> ejs;
            while (true) {
                uint32_t jf = compile_cond_jump(false, 0); S.match(Tok::Colon);
                compile_block(); S.skip_newlines();
                if (S.peek().type == Tok::Elif || S.peek().type == Tok::Else) ejs.push_back(E.emit(OP_JMP, 0));
                E.patch_jmp(jf, static_cast<uint32_t>(S.lines().size()));
                if (S.match(Tok::Elif)) continue;
                if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); }
                break;
            }
            uint32_t el = static_cast<uint32_t>(S.lines().size()); for (uint32_t j : ejs) E.patch_jmp(j, el); return;
        }

        if (t == Tok::Ident && S.peek(1).type == Tok::Comma) {
            std::vector<std::string> tgts; tgts.emplace_back(S.advance().text);
            while (S.match(Tok::Comma)) if (S.peek().type == Tok::Ident) tgts.emplace_back(S.advance().text);
            if (S.match(Tok::Assign)) {
                std::vector<Val> rvs; rvs.push_back(expr()); while (S.match(Tok::Comma)) rvs.push_back(expr());
                if (rvs.size() == 1 && tgts.size() > 1) {
                    Val tup = rvs[0];
                    for (size_t k = 0; k < tgts.size(); ++k) {
                        S.ctx().var_defined.insert(tgts[k]); uint8_t ds = E.get_var(tgts[k]); S.ctx().var_types[tgts[k]] = TY_INT;
                        uint8_t dh = E.dst_hw(ds, 0); E.emit(OP_ARR_GET_CHK, dh, E.as_hw(tup, 0), E.as_hw(Val{0,true,static_cast<int64_t>(k)}, 1)); E.commit_dst(ds, dh);
                    }
                } else {
                    std::vector<uint8_t> ts;
                    for (size_t k = 0; k < tgts.size() && k < rvs.size(); ++k) {
                        if (rvs[k].type == TY_FLOAT) { uint8_t tx = E.alloc_xtemp(); E.store_xmm(tx, true, rvs[k]); ts.push_back(tx); }
                        else { uint8_t g = E.alloc_hidden(); E.store_val(g, rvs[k]); ts.push_back(g); }
                    }
                    for (size_t k = 0; k < tgts.size() && k < ts.size(); ++k) {
                        const auto& nm = tgts[k]; const Val& rv = rvs[k];
                        S.ctx().var_defined.insert(nm); S.ctx().var_types[nm] = rv.type; if (rv.cls_idx >= 0) S.ctx().var_cls[nm] = rv.cls_idx;
                        if (rv.type == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(nm); E.store_xmm(xs, xr, Val{ts[k],false,0,-1,TY_FLOAT,false,true}); }
                        else { E.store_val(E.get_var(nm), Val{ts[k],false,0,rv.cls_idx,rv.type,rv.u31}); E.free_hidden(ts[k]); }
                    }
                }
                return;
            }
        }

        if (t == Tok::Ident) {
            if (S.peek(1).type == Tok::Colon) {
                std::string nm(S.advance().text); S.advance(); Token tt = S.advance(); ValType at = TY_INT;
                bool af = (tt.type == Tok::FloatCast || tt.text == "float");
                if (af) at = TY_FLOAT; else if (tt.type == Tok::StrCast) at = TY_STR;
                else if (tt.text == "dict") at = TY_DICT; else if (tt.text == "list") at = TY_LIST; else if (tt.text == "bool") at = TY_BOOL;
                if (S.match(Tok::LBracket)) { int d = 1; while (d > 0 && S.peek().type != Tok::Eof) { if (S.peek().type==Tok::LBracket) ++d; else if (S.peek().type==Tok::RBracket) --d; S.advance(); } }
                if (S.match(Tok::Assign)) {
                    S.ctx().var_defined.insert(nm); Val v = expr(); if (af && v.type != TY_FLOAT) v = E.promote_float(v);
                    if (v.cls_idx >= 0) S.ctx().var_cls[nm] = v.cls_idx;
                    S.ctx().var_types[nm] = (v.type == TY_INT && at != TY_INT) ? at : v.type;
                    if (v.type == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(nm); E.store_xmm(xs, xr, v); }
                    else { uint8_t d = E.get_var(nm); S.ctx().slot_u31[d] = v.u31; E.store_val(d, v); }
                }
                return;
            }
            if (S.peek(1).type == Tok::LBracket) {
                std::string nm(S.advance().text); if (!S.ctx().var_defined.count(nm)) E.warn_undef(nm);
                if (S.ctx().unrolled_dicts.count(nm)) {
                    S.match(Tok::LBracket); std::string kid; Val kv; DictFeature::parse_const_key(S.toks, S.cur, kid, kv); S.match(Tok::RBracket);
                    auto& ud = S.ctx().unrolled_dicts[nm]; auto& ent = ud.entries[kid];
                    if (S.match(Tok::Assign)) {
                        Val rhs = expr();
                        if (rhs.type == TY_FLOAT) { if (!ent.is_xmm) { auto [xs, xr] = E.get_xmm_var("__ud_" + nm + "_" + kid); ent.slot = xs; ent.is_xmm = xr; } E.store_xmm(ent.slot, ent.is_xmm, rhs); }
                        else { if (!ent.slot && !ent.present) ent.slot = IrEmitter::alloc_slot_from(S.ctx()); ent.is_xmm = false; E.store_val(ent.slot, rhs); S.ctx().slot_u31[ent.slot] = rhs.u31; }
                        ent.type = rhs.type; if (!ent.present) { ent.present = true; ++ud.const_len; }
                    } else if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) {
                        bool sub = S.toks[S.cur - 1].type == Tok::MinusAssign; Val rhs = expr();
                        if (ent.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                            uint8_t rx = E.as_xmm(rhs, 1);
                            if (ent.is_xmm) E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, ent.slot, rx);
                            else { E.emit(OP_XLOAD_MEM, 0, ent.slot); E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx); E.emit(OP_XSTORE_MEM, ent.slot, 0); }
                            ent.type = TY_FLOAT;
                        } else { uint8_t dh = E.as_hw(Val{ent.slot,false,0}, 0); E.emit(sub ? OP_SUB_RR : OP_ADD_RR, dh, E.as_hw(rhs, 1)); E.commit_dst(ent.slot, dh); S.ctx().slot_u31[ent.slot] = false; }
                    }
                    return;
                }
                uint8_t as = E.get_var(nm);
                ValType vty = S.ctx().var_types.count(nm) ? S.ctx().var_types.at(nm) : TY_INT;
                int vcls = S.ctx().var_cls.count(nm) ? S.ctx().var_cls.at(nm) : -1;
                S.match(Tok::LBracket); Val idx = expr(); S.match(Tok::RBracket);
                if (vcls >= 0) if (int mi = S.classes[vcls].find_method("__setitem__"); mi >= 0 && S.match(Tok::Assign)) {
                    emit_call_to_fid(S.classes[vcls].methods[mi].func_id, {Val{as,false,0,vcls,vty}, idx, expr()}, {}, -1, false, -1, TY_NONE); return;
                }
                if (vty == TY_DICT) {
                    idx = DictFeature::normalize_key(E, idx);
                    if (S.match(Tok::Assign)) { Val rhs = expr(); S.ctx().dict_val_types[nm] = rhs.type; S.ctx().dict_key_types[nm] = idx.type; E.call_c3(&gsl_bridge_dict_set, Val{as,false,0}, idx, rhs, TY_NONE); }
                    else if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) {
                        bool sub = S.toks[S.cur - 1].type == Tok::MinusAssign; Val rhs = expr();
                        ValType dvt = S.ctx().dict_val_types.count(nm) ? S.ctx().dict_val_types.at(nm) : TY_INT;
                        Val cur = E.call_c2(&gsl_bridge_dict_get, Val{as,false,0}, idx, dvt);
                        if (dvt == TY_FLOAT || rhs.type == TY_FLOAT) {
                            S.ctx().dict_val_types[nm] = TY_FLOAT;
                            uint8_t xt = E.alloc_xtemp(); E.emit(OP_GP2X, xt, E.as_hw(cur, 0));
                            E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, xt, E.as_xmm(rhs, 1));
                            E.call_c3(&gsl_bridge_dict_set, Val{as,false,0}, idx, Val{xt,false,0,-1,TY_FLOAT,false,true}, TY_NONE);
                        } else {
                            uint8_t dh = E.as_hw(cur, 0); E.emit(sub ? OP_SUB_RR : OP_ADD_RR, dh, E.as_hw(rhs, 1)); E.commit_dst(cur.slot, dh);
                            E.call_c3(&gsl_bridge_dict_set, Val{as,false,0}, idx, cur, TY_NONE);
                        }
                    }
                    return;
                }
                if (S.match(Tok::Assign)) ListFeature::set_item(E, as, nm, idx, expr());
                else if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) ListFeature::set_item(E, as, nm, idx, expr(), true, S.toks[S.cur-1].type==Tok::MinusAssign);
                return;
            }
            if (S.peek(1).type == Tok::Dot) {
                std::string on(S.advance().text); if (S.module_aliases.count(on)) { expr(); return; }
                if (!S.ctx().var_defined.count(on)) E.warn_undef(on);
                Val co{ E.get_var(on), false, 0, S.ctx().var_cls.count(on)?S.ctx().var_cls.at(on):-1, S.ctx().var_types.count(on)?S.ctx().var_types.at(on):TY_INT };
                S.advance(); std::string mem(S.advance().text);
                while (S.peek().type == Tok::Dot) { co = OopFeature::get_attr(E, co, mem); S.advance(); mem = std::string(S.advance().text); }
                if (S.match(Tok::LParen)) { emit_method_call(co, on, mem, -1); return; }
                if (S.match(Tok::LBracket)) {
                    Val idx = expr(); S.match(Tok::RBracket); S.match(Tok::Assign); Val rhs = expr();
                    int fi = (co.cls_idx >= 0) ? S.classes[co.cls_idx].find_field(mem) : -1;
                    if (fi >= 0) {
                        const auto& fld = S.classes[co.cls_idx].fields[fi]; Val bv = OopFeature::bias_sub(E, rhs, fld.bias); uint8_t ph = E.as_hw(co, 0);
                        if (fld.kind == FLD_PBIT_ARR) {
                            uint64_t m = fld.bit_cnt >= 64 ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
                            if (idx.is_const) E.emit(OP_SET_BIT_CONST, ph, fld.slot_off, static_cast<uint8_t>(fld.bit_pos + idx.imm * fld.bit_cnt), m, E.as_hw(bv, 1));
                            else E.emit(OP_PBIT_SET, ph, E.as_hw(idx, 1), E.as_hw(bv, 2), static_cast<uint64_t>(fld.bit_pos) | (static_cast<uint64_t>(fld.bit_cnt) << 8) | (static_cast<uint64_t>(fld.slot_off) << 16), m);
                        } else if (fld.kind == FLD_ARR) {
                            uint8_t br = E.alloc_temp(), bh = E.dst_hw(br, 0); if (bh != ph) E.emit(OP_MOV_RR, bh, ph);
                            if (fld.slot_off) E.emit(OP_ADD_RI32, bh, static_cast<uint32_t>(fld.slot_off * 8));
                            E.emit(OP_ARR_SET, bh, E.as_hw(idx, 1), E.as_hw(bv, 2));
                        } else E.emit(OP_PTR_ARR_SET, ph, fld.slot_off, E.as_hw(idx, 1), E.as_hw(bv, 2));
                    }
                    return;
                }
                if (S.match(Tok::Assign)) {
                    if (co.cls_idx >= 0) {
                        auto& fld = OopFeature::get_or_add_field(S, co.cls_idx, mem);
                        if (S.peek().type == Tok::LBracket && (fld.kind == FLD_PBIT_ARR || fld.kind == FLD_ARR)) {
                            std::vector<int64_t> els; S.match(Tok::LBracket);
                            while (S.peek().type != Tok::RBracket && S.peek().type != Tok::Eof) { els.push_back(OopFeature::parse_sint(S)); S.match(Tok::Comma); }
                            S.match(Tok::RBracket);
                            if (S.match(Tok::Star)) { int64_t rep = S.advance().val; auto b = els; els.clear(); for (int64_t i = 0; i < rep; ++i) els.insert(els.end(), b.begin(), b.end()); }
                            uint8_t ph = E.as_hw(co, 0);
                            for (size_t i = 0; i < els.size(); ++i) {
                                uint8_t vh = E.as_hw(OopFeature::bias_sub(E, Val{0,true,els[i]}, fld.bias), 1);
                                if (fld.kind == FLD_PBIT_ARR) E.emit(OP_SET_BIT_CONST, ph, fld.slot_off, static_cast<uint8_t>(fld.bit_pos+i*fld.bit_cnt), fld.bit_cnt>=64?~0ULL:((1ULL<<fld.bit_cnt)-1ULL), vh);
                                else E.emit(OP_STORE_PTR_OFF, ph, fld.slot_off + i, vh);
                            }
                            return;
                        }
                    }
                    OopFeature::set_attr(E, co, mem, expr()); return;
                }
                if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) {
                    bool sub = S.toks[S.cur - 1].type == Tok::MinusAssign; Val rhs = expr();
                    if (co.cls_idx >= 0) {
                        auto& fld = OopFeature::get_or_add_field(S, co.cls_idx, mem); uint8_t ph = E.as_hw(co, 0), ch = E.dst_hw(E.alloc_temp(), 1);
                        E.emit(OP_LOAD_PTR_OFF, ch, ph, fld.slot_off);
                        if (fld.val_type == TY_FLOAT || rhs.type == TY_FLOAT) {
                            fld.val_type = TY_FLOAT; E.emit(OP_GP2X, 0, ch); E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, 0, E.as_xmm(rhs, 1));
                            E.emit(OP_X2GP, 1, 0); E.emit(OP_STORE_PTR_OFF, ph, fld.slot_off, 1);
                        } else { E.emit(sub ? OP_SUB_RR : OP_ADD_RR, ch, E.as_hw(rhs, 2)); E.emit(OP_STORE_PTR_OFF, ph, fld.slot_off, ch); }
                    }
                    return;
                }
                return;
            }
            if (S.peek(1).type == Tok::Assign) {
                std::string nm(S.advance().text); S.advance(); S.ctx().var_defined.insert(nm); S.const_list_lens.erase(nm);
                if (S.peek().type == Tok::LBrace) {
                    StrFlatSet ukeys(16); bool ls = true;
                    if (DictFeature::can_unroll(S, nm, S.cur, ukeys, ls)) {
                        S.advance(); UnrolledDict ud; ud.len_known = ls;
                        ukeys.for_each([&](std::string_view k) { ud.entries[k] = UnrolledDictEntry{IrEmitter::alloc_slot_from(S.ctx()), TY_INT, false, false}; });
                        while (S.peek().type != Tok::RBrace && S.peek().type != Tok::Eof) {
                            std::string kid; Val kv; DictFeature::parse_const_key(S.toks, S.cur, kid, kv); S.match(Tok::Colon); Val val = expr();
                            auto& ent = ud.entries[kid];
                            if (val.type == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var("__ud_" + nm + "_" + kid); ent.slot = xs; ent.is_xmm = xr; E.store_xmm(xs, xr, val); }
                            else { E.store_val(ent.slot, val); S.ctx().slot_u31[ent.slot] = val.u31; }
                            ent.type = val.type; if (!ent.present) { ent.present = true; ++ud.const_len; }
                            S.match(Tok::Comma);
                        }
                        S.match(Tok::RBrace); S.ctx().unrolled_dicts[nm] = std::move(ud); S.ctx().var_types[nm] = TY_DICT; return;
                    }
                }
                S.ctx().unrolled_dicts.erase(nm);
                if (S.peek().type == Tok::LBracket) {
                    size_t sc = S.cur + 1; int bd = 1; int64_t cm = 0; bool he = false, ic = false;
                    while (sc < S.toks.size() && bd > 0) {
                        Tok st = S.toks[sc].type;
                        if (st == Tok::LBracket) ++bd; else if (st == Tok::RBracket) --bd;
                        else if (bd == 1 && st == Tok::For) ic = true; else if (bd == 1 && st == Tok::Comma) ++cm; else if (bd == 1) he = true;
                        ++sc;
                    }
                    if (!ic) {
                        if (sc < S.toks.size() && S.toks[sc].type == Tok::Star && sc + 1 < S.toks.size() && S.toks[sc+1].type == Tok::IntLit && !cm && he) S.const_list_lens[nm] = S.toks[sc+1].val;
                        else if (sc >= S.cur + 1 && (sc >= S.toks.size() || S.toks[sc].type != Tok::Star)) S.const_list_lens[nm] = he ? (cm + 1) : 0;
                    }
                }
                bool ax = (S.ctx().var_types.count(nm) && S.ctx().var_types.at(nm) == TY_FLOAT && S.ctx().xmm_var_slots.count(nm));
                Val v;
                if (ax) { auto [xs, xr] = E.get_xmm_var(nm); v = expr(xr ? static_cast<int>(xs) : -1, xr); }
                else    { v = expr(E.get_var(nm), false); }
                if (v.cls_idx >= 0) S.ctx().var_cls[nm] = v.cls_idx; S.ctx().var_types[nm] = v.type;
                if (v.type == TY_LIST && !S.lines().empty()) {
                    const auto& last = S.lines().back();
                    uint64_t fn_a = (last.opcodes[0]==OP_CALL_I64_1) ? last.operands[2] : (last.opcodes[0]==OP_CALL_I64_2 ? last.operands[3] : 0);
                    if (fn_a == reinterpret_cast<uint64_t>(&gsl_bridge_str_split) || fn_a == reinterpret_cast<uint64_t>(&gsl_bridge_dict_keys)) S.ctx().list_elem_types[nm] = TY_STR;
                    else if (fn_a == reinterpret_cast<uint64_t>(&gsl_bridge_str_chars) || fn_a == reinterpret_cast<uint64_t>(&gsl_bridge_str8_chars)) S.ctx().list_elem_types[nm] = TY_STR8;
                    else if (fn_a == reinterpret_cast<uint64_t>(&gsl_bridge_list_set_etype) && S.lines().size() >= 2) {
                        const auto& p2 = S.lines()[S.lines().size() - 2];
                        if (p2.opcodes[0] == OP_LOAD_IMM32_R) S.ctx().list_elem_types[nm] = static_cast<ValType>(p2.operands[1]);
                    }
                }
                if (v.type == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(nm); E.store_xmm(xs, xr, v); }
                else { uint8_t d = E.get_var(nm); S.ctx().slot_u31[d] = v.u31; E.store_val(d, v); }
                return;
            }
            Tok aug = S.peek(1).type;
            if (aug >= Tok::PlusAssign && aug <= Tok::ShrAssign) {
                std::string nm(S.advance().text); S.advance(); if (!S.ctx().var_defined.count(nm)) E.warn_undef(nm);
                uint8_t d = E.get_var(nm); ValType dt = S.ctx().var_types.count(nm) ? S.ctx().var_types.at(nm) : TY_INT; S.ctx().slot_u31[d] = false;
                Val rhs = expr();
                if (aug == Tok::PlusAssign || aug == Tok::MinusAssign) {
                    bool sub = (aug == Tok::MinusAssign);
                    if ((dt == TY_STR || dt == TY_STR8 || rhs.type == TY_STR || rhs.type == TY_STR8) && !sub) {
                        S.ctx().var_types[nm] = TY_STR; E.call_c2(&gsl_bridge_str_cat, StrFeature::promote(E, Val{d,false,0,-1,dt}), StrFeature::promote(E, rhs), TY_STR, d); return;
                    }
                    if (dt == TY_FLOAT || rhs.type == TY_FLOAT) {
                        auto [xs, xr] = E.get_xmm_var(nm); if (dt != TY_FLOAT) E.store_xmm(xs, xr, E.promote_float(Val{d,false,0,-1,dt}));
                        S.ctx().var_types[nm] = TY_FLOAT; uint8_t rx = E.as_xmm(rhs, 1);
                        if (xr) E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, xs, rx); else { E.emit(OP_XLOAD_MEM, 0, xs); E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx); E.emit(OP_XSTORE_MEM, xs, 0); }
                        return;
                    }
                    if (rhs.is_const) {
                        int64_t dl = sub ? -rhs.imm : rhs.imm;
                        if (dl >= -128 && dl <= 127) { if (IrEmitter::is_hw_slot(d)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(d), static_cast<uint8_t>(static_cast<int8_t>(dl))); else E.emit(OP_ADD_MEM_I8, d, static_cast<uint8_t>(static_cast<int8_t>(dl))); return; }
                        if (dl >= INT32_MIN && dl <= INT32_MAX) { uint8_t dh = E.as_hw(Val{d,false,0}, 0); E.emit(OP_ADD_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(dl))); E.commit_dst(d, dh); return; }
                    }
                    uint8_t dh = E.as_hw(Val{d,false,0}, 0); E.emit(sub ? OP_SUB_RR : OP_ADD_RR, dh, E.as_hw(rhs, 1)); E.commit_dst(d, dh); return;
                }
                if ((aug == Tok::MulAssign && (dt == TY_FLOAT || rhs.type == TY_FLOAT)) || aug == Tok::DivAssign) {
                    auto [xs, xr] = E.get_xmm_var(nm); if (dt != TY_FLOAT) E.store_xmm(xs, xr, E.promote_float(Val{d,false,0,-1,dt}));
                    S.ctx().var_types[nm] = TY_FLOAT; uint8_t rx = E.as_xmm(rhs, 1), op = (aug == Tok::DivAssign) ? OP_XDIV_RR : OP_XMUL_RR;
                    if (xr) E.emit(op, xs, rx); else { E.emit(OP_XLOAD_MEM, 0, xs); E.emit(op, 0, rx); E.emit(OP_XSTORE_MEM, xs, 0); }
                    return;
                }
                if (aug == Tok::FloorDivAssign || aug == Tok::ModAssign) {
                    E.call_c2(aug == Tok::FloorDivAssign ? &gsl_bridge_py_floordiv : &gsl_bridge_py_mod, Val{d,false,0}, rhs, TY_INT, d); return;
                }
                if (aug == Tok::PowAssign) { E.call_c2(&gsl_bridge_ipow, Val{d,false,0}, rhs, TY_INT, d); return; }
                uint8_t dh = E.as_hw(Val{d,false,0}, 0);
                if (aug == Tok::MulAssign) { if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) E.emit(OP_MUL_RI32, dh, dh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); else E.emit(OP_MUL_RR, dh, E.as_hw(rhs, 1)); }
                else if (aug == Tok::AndAssign) { if (rhs.is_const && rhs.imm>=INT32_MIN&&rhs.imm<=INT32_MAX) E.emit(OP_AND_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); else E.emit(OP_AND_RR, dh, E.as_hw(rhs, 1)); }
                else if (aug == Tok::OrAssign)  { if (rhs.is_const && rhs.imm>=INT32_MIN&&rhs.imm<=INT32_MAX) E.emit(OP_OR_RI32,  dh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); else E.emit(OP_OR_RR,  dh, E.as_hw(rhs, 1)); }
                else if (aug == Tok::XorAssign) { if (rhs.is_const && rhs.imm>=INT32_MIN&&rhs.imm<=INT32_MAX) E.emit(OP_XOR_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); else E.emit(OP_XOR_RR, dh, E.as_hw(rhs, 1)); }
                else if (aug == Tok::ShlAssign) { if (rhs.is_const && rhs.imm>=0&&rhs.imm<64) E.emit(OP_SHL_RI8, dh, static_cast<uint8_t>(rhs.imm)); else E.emit(OP_SHL_RR, dh, E.as_hw(rhs, 1)); }
                else if (aug == Tok::ShrAssign) { if (rhs.is_const && rhs.imm>=0&&rhs.imm<64) E.emit(OP_SAR_RI8, dh, static_cast<uint8_t>(rhs.imm)); else E.emit(OP_SAR_RR, dh, E.as_hw(rhs, 1)); }
                E.commit_dst(d, dh); return;
            }
            if (S.peek(1).type == Tok::LParen) { expr(); return; }
        }
        S.advance();
    }

    uint32_t compile_cond_jump(bool jt, uint32_t tgt) {
        Val lhs = bit_or(); Tok op = S.peek().type; bool nin = (op == Tok::Not && S.peek(1).type == Tok::In);
        if (op == Tok::In || nin) {
            if (nin) S.advance(); S.advance(); bool wt = nin ? !jt : jt;
            if (S.peek().type == Tok::Ident && S.ctx().unrolled_dicts.count(S.peek().text)) {
                const auto& ud = S.ctx().unrolled_dicts.at(S.advance().text); std::string kid = DictFeature::const_key_id(lhs);
                return E.emit(wt ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(Val{0,true,(ud.entries.count(kid)&&ud.entries.at(kid).present)?1:0}, 0), tgt);
            }
            Val rhs = bit_or();
            if (rhs.cls_idx >= 0) if (int mi = S.classes[rhs.cls_idx].find_method("__contains__"); mi >= 0) {
                Val r = emit_call_to_fid(S.classes[rhs.cls_idx].methods[mi].func_id, {rhs, lhs}, {}, -1, false, -1, TY_BOOL);
                return E.emit(wt ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(r, 0), tgt);
            }
            Val res = (rhs.type == TY_DICT) ? E.call_c2(&gsl_bridge_dict_has, rhs, DictFeature::normalize_key(E, lhs), TY_BOOL)
                    : (rhs.type == TY_STR || rhs.type == TY_STR8) ? E.call_c2(&gsl_bridge_str_in, StrFeature::promote(E, lhs), StrFeature::promote(E, rhs), TY_BOOL)
                    : E.call_c2(&gsl_bridge_list_has, rhs, lhs, TY_BOOL);
            return E.emit(wt ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(res, 0), tgt);
        }
        if (op == Tok::Is) { S.advance(); bool n = S.match(Tok::Not); Val rhs = bit_or(); return E.emit((n?!jt:jt) ? OP_CMP_JE : OP_CMP_JNE, E.as_hw(lhs, 0), E.as_hw(rhs, 1), tgt); }
        if ((op >= Tok::Eq && op <= Tok::Ge) && S.peek(1).type != Tok::And && S.peek(1).type != Tok::Or) {
            S.advance(); Val rhs = bit_or(); Tok nt = S.peek().type;
            if (nt != Tok::And && nt != Tok::Or && !(nt >= Tok::Eq && nt <= Tok::Ge)) {
                Val dc; if (OopFeature::try_cmp(E, lhs, op, rhs, -1, dc)) return E.emit(jt ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(dc, 0), tgt);
                if ((lhs.type == TY_STR || rhs.type == TY_STR) && (op == Tok::Eq || op == Tok::Ne)) {
                    Val eq = StrFeature::eq(E, lhs, rhs, false);
                    return E.emit(((op == Tok::Eq) ? jt : !jt) ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(eq, 0), tgt);
                }
                if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                    static constexpr uint8_t JT[6] = {OP_XCMP_JE,OP_XCMP_JNE,OP_XCMP_JB,OP_XCMP_JBE,OP_XCMP_JA,OP_XCMP_JAE};
                    static constexpr uint8_t JF[6] = {OP_XCMP_JNE,OP_XCMP_JE,OP_XCMP_JAE,OP_XCMP_JA,OP_XCMP_JBE,OP_XCMP_JB};
                    return E.emit((jt?JT:JF)[static_cast<int>(op)-static_cast<int>(Tok::Eq)], E.as_xmm(lhs, 0), E.as_xmm(rhs, 1), tgt);
                }
                if (rhs.is_const && !rhs.imm && (op == Tok::Eq || op == Tok::Ne)) {
                    bool tnz = (op == Tok::Eq) ? !jt : jt;
                    if (!lhs.is_const && IrEmitter::is_hw_slot(lhs.slot) && !S.lines().empty()) {
                        auto& pv = S.lines().back();
                        if ((pv.opcodes[0]==OP_MOD_CONST_U32||pv.opcodes[0]==OP_MOD_CONST_U32_FAST) && pv.operands[0]==IrEmitter::slot_to_hw(lhs.slot)) {
                            bool fst = (pv.opcodes[0]==OP_MOD_CONST_U32_FAST); uint64_t ra = pv.operands[1]; uint32_t C = static_cast<uint32_t>(pv.operands[2]);
                            if ((C&1u)==1u && C>=3u) {
                                uint32_t inv=C; for(int k=0;k<4;++k) inv*=2u-C*inv; uint32_t mq=0xFFFFFFFFu/C;
                                if (fst) { pv.opcodes[0]=tnz?OP_MOD_NZ_JMP_FAST:OP_MOD_Z_JMP_FAST; pv.operands[0]=ra; pv.operands[1]=inv; pv.operands[2]=mq; pv.operands[3]=tgt; }
                                else { pv.opcodes[0]=tnz?OP_MOD_NZ_JMP:OP_MOD_Z_JMP; pv.operands[0]=ra; pv.operands[1]=C; pv.operands[2]=inv; pv.operands[3]=mq; pv.operands[4]=tgt; }
                                return static_cast<uint32_t>(S.lines().size() - 1);
                            }
                        } else if ((pv.opcodes[0]==OP_MOD_POW2_U32||pv.opcodes[0]==OP_MOD_POW2_U32_FAST) && pv.operands[0]==IrEmitter::slot_to_hw(lhs.slot)) {
                            pv.opcodes[0] = tnz ? OP_TEST_MASK_JNZ : OP_TEST_MASK_JZ; pv.operands[0]=pv.operands[1]; pv.operands[1]=pv.operands[2]; pv.operands[2]=tgt;
                            return static_cast<uint32_t>(S.lines().size() - 1);
                        }
                    }
                    return E.emit(tnz ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(lhs, 0), tgt);
                }
                int ci = static_cast<int>(op) - static_cast<int>(Tok::Eq);
                if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) {
                    static constexpr uint8_t JT[6] = {OP_CMP_RI_JE,OP_CMP_RI_JNE,OP_CMP_RI_JL,OP_CMP_RI_JLE,OP_CMP_RI_JG,OP_CMP_RI_JGE};
                    static constexpr uint8_t JF[6] = {OP_CMP_RI_JNE,OP_CMP_RI_JE,OP_CMP_RI_JGE,OP_CMP_RI_JG,OP_CMP_RI_JLE,OP_CMP_RI_JL};
                    return E.emit((jt?JT:JF)[ci], E.as_hw(lhs, 0), static_cast<uint32_t>(static_cast<int32_t>(rhs.imm)), tgt);
                }
                static constexpr uint8_t JT[6] = {OP_CMP_JE,OP_CMP_JNE,OP_CMP_JL,OP_CMP_JLE,OP_CMP_JG,OP_CMP_JGE};
                static constexpr uint8_t JF[6] = {OP_CMP_JNE,OP_CMP_JE,OP_CMP_JGE,OP_CMP_JG,OP_CMP_JLE,OP_CMP_JL};
                return E.emit((jt?JT:JF)[ci], E.as_hw(lhs, 0), E.as_hw(rhs, 1), tgt);
            }
            lhs = eval_cmp_chain(lhs, op, rhs, -1);
        }
        while (S.peek().type == Tok::And || S.peek().type == Tok::Or) {
            bool is_and = (S.advance().type == Tok::And); uint8_t tmp = E.alloc_temp(); E.store_val(tmp, lhs);
            uint32_t sj = E.emit(lhs.type==TY_FLOAT?(is_and?OP_FTEST_JZ:OP_FTEST_JNZ):(is_and?OP_TEST_JZ:OP_TEST_JNZ), E.as_hw(Val{tmp,false,0},0), 0);
            Val rhs = comparison(); E.store_val(tmp, rhs); E.patch_jmp(sj, static_cast<uint32_t>(S.lines().size()));
            lhs = Val{tmp, false, 0, -1, rhs.type, rhs.u31};
        }
        Val bval; if (OopFeature::try_unary(E, lhs, "__bool__", -1, false, bval) || OopFeature::try_unary(E, lhs, "__len__", -1, false, bval)) lhs = bval;
        if (lhs.type == TY_FLOAT) return E.emit(jt ? OP_XTEST_JNZ : OP_XTEST_JZ, E.as_xmm(lhs, 1), tgt);
        return E.emit(jt ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(lhs, 0), tgt);
    }

    Val expr(int ts = -1, bool tx = false) { return ternary(ts, tx); }

    Val ternary(int ts = -1, bool tx = false) {
        Val lhs = logic_or(ts, tx);
        if (S.match(Tok::If)) {
            Val cond = logic_or(-1, false); S.match(Tok::Else); bool ux = (lhs.type == TY_FLOAT);
            uint32_t jf = E.emit(cond.type == TY_FLOAT ? OP_XTEST_JZ : OP_TEST_JZ, cond.type == TY_FLOAT ? E.as_xmm(cond, 1) : E.as_hw(cond, 0), 0);
            uint8_t dx = ux ? ((tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp()) : 0;
            uint8_t dg = (!ux && !tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp();
            if (ux) E.store_xmm(dx, true, lhs); else E.store_val(dg, lhs);
            uint32_t je = E.emit(OP_JMP, 0);
            E.patch_jmp(jf, static_cast<uint32_t>(S.lines().size())); Val fv = ternary(-1, ux);
            if (fv.type == TY_FLOAT && !ux) { ux = true; dx = E.alloc_xtemp(); E.store_xmm(dx, true, fv); }
            else if (ux) E.store_xmm(dx, true, fv); else E.store_val(dg, fv);
            E.patch_jmp(je, static_cast<uint32_t>(S.lines().size()));
            return ux ? Val{dx,false,0,-1,TY_FLOAT,false,true} : Val{dg,false,0,lhs.cls_idx,lhs.type};
        }
        return lhs;
    }

    Val logic_or(int ts = -1, bool tx = false) {
        Val lhs = logic_and(ts, tx);
        while (S.match(Tok::Or)) {
            uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(); E.store_val(dst, lhs);
            uint32_t jt = E.emit(lhs.type==TY_FLOAT?OP_FTEST_JNZ:OP_TEST_JNZ, E.as_hw(Val{dst,false,0}, 0), 0);
            Val rhs = logic_and(dst, false); E.store_val(dst, rhs); E.patch_jmp(jt, static_cast<uint32_t>(S.lines().size()));
            lhs = Val{dst, false, 0, -1, rhs.type, lhs.u31 && rhs.u31};
        }
        return lhs;
    }

    Val logic_and(int ts = -1, bool tx = false) {
        Val lhs = logic_not(tx ? -1 : ts);
        while (S.match(Tok::And)) {
            uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(); E.store_val(dst, lhs);
            uint32_t jf = E.emit(lhs.type==TY_FLOAT?OP_FTEST_JZ:OP_TEST_JZ, E.as_hw(Val{dst,false,0}, 0), 0);
            Val rhs = logic_not(dst); E.store_val(dst, rhs); E.patch_jmp(jf, static_cast<uint32_t>(S.lines().size()));
            lhs = Val{dst, false, 0, -1, rhs.type, lhs.u31 && rhs.u31};
        }
        return lhs;
    }

    Val logic_not(int ts = -1) {
        if (S.match(Tok::Not)) {
            Val in = logic_not(-1);
            if (in.is_const) return Val{0, true, ((in.type==TY_FLOAT)?(std::bit_cast<double>(in.imm)==0.0):(in.imm==0))?1:0, -1, TY_BOOL, true};
            uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
            E.emit(OP_NOT_R, dh, E.as_hw(in, 1)); E.commit_dst(dst, dh); return Val{dst, false, 0, -1, TY_BOOL, true};
        }
        return comparison(ts);
    }

    Val eval_single_cmp(Val a, Tok op, Val b, int dh_hint) {
        Val dc; if (OopFeature::try_cmp(E, a, op, b, dh_hint, dc)) return dc;
        if ((a.type == TY_STR || b.type == TY_STR) && (op == Tok::Eq || op == Tok::Ne)) return StrFeature::eq(E, a, b, op == Tok::Ne, dh_hint);
        int ci = static_cast<int>(op) - static_cast<int>(Tok::Eq);
        if (a.type == TY_FLOAT || b.type == TY_FLOAT) {
            if (a.is_const && b.is_const) {
                double da = a.type==TY_FLOAT?std::bit_cast<double>(a.imm):static_cast<double>(a.imm);
                double db = b.type==TY_FLOAT?std::bit_cast<double>(b.imm):static_cast<double>(b.imm);
                bool r = ci==0?(da==db):ci==1?(da!=db):ci==2?(da<db):ci==3?(da<=db):ci==4?(da>db):(da>=db);
                return Val{0, true, r?1:0, -1, TY_BOOL, true};
            }
            static constexpr uint8_t XS[6] = {OP_XSET_EQ,OP_XSET_NE,OP_XSET_LT,OP_XSET_LE,OP_XSET_GT,OP_XSET_GE};
            uint8_t dst = dh_hint >= 0 ? static_cast<uint8_t>(dh_hint) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
            E.emit(XS[ci], dh, E.as_xmm(a, 0), E.as_xmm(b, 1)); E.commit_dst(dst, dh); return Val{dst, false, 0, -1, TY_BOOL, true};
        }
        if (a.is_const && b.is_const) {
            bool r = ci==0?(a.imm==b.imm):ci==1?(a.imm!=b.imm):ci==2?(a.imm<b.imm):ci==3?(a.imm<=b.imm):ci==4?(a.imm>b.imm):(a.imm>=b.imm);
            return Val{0, true, r?1:0, -1, TY_BOOL, true};
        }
        static constexpr uint8_t GS[6] = {OP_SET_EQ,OP_SET_NE,OP_SET_LT,OP_SET_LE,OP_SET_GT,OP_SET_GE};
        uint8_t dst = dh_hint >= 0 ? static_cast<uint8_t>(dh_hint) : E.alloc_temp(), lh = E.as_hw(a, 1), rh = E.as_hw(b, 2), dh = E.dst_hw(dst, 0);
        if (!b.is_const && dh == rh) dh = 0;
        E.emit(GS[ci], dh, lh, rh);
        if (IrEmitter::is_hw_slot(dst) && dh != IrEmitter::slot_to_hw(dst)) E.emit(OP_MOV_RR, IrEmitter::slot_to_hw(dst), dh); else E.commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_BOOL, true};
    }

    Val eval_cmp_chain(Val lhs, Tok op, Val rhs, int ts) {
        uint8_t ms = E.alloc_hidden(); E.store_val(ms, rhs);
        Val acc = eval_single_cmp(lhs, op, Val{ms,false,0,rhs.cls_idx,rhs.type,rhs.u31}, -1);
        while (S.peek().type >= Tok::Eq && S.peek().type <= Tok::Ge) {
            Tok nop = S.advance().type; Val nr = bit_or(-1, false);
            uint8_t ns = E.alloc_hidden(); E.store_val(ns, nr);
            Val c2 = eval_single_cmp(Val{ms,false,0,rhs.cls_idx,rhs.type,rhs.u31}, nop, Val{ns,false,0,nr.cls_idx,nr.type,nr.u31}, -1);
            uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0), ah = E.as_hw(acc, 0);
            if (dh != ah) E.emit(OP_MOV_RR, dh, ah); E.emit(OP_AND_RR, dh, E.as_hw(c2, 1)); E.commit_dst(dst, dh);
            acc = Val{dst, false, 0, -1, TY_BOOL, true}; E.free_hidden(ms); ms = ns; rhs = nr;
        }
        E.free_hidden(ms); return acc;
    }

    Val comparison(int ts = -1) {
        Val lhs = bit_or(ts, false); Tok op = S.peek().type; bool nin = (op == Tok::Not && S.peek(1).type == Tok::In);
        if (op == Tok::In || nin) {
            if (nin) S.advance(); S.advance();
            if (S.peek().type == Tok::Ident && S.ctx().unrolled_dicts.count(S.peek().text)) {
                const auto& ud = S.ctx().unrolled_dicts.at(S.advance().text); std::string kid = DictFeature::const_key_id(lhs);
                bool f = ud.entries.count(kid) && ud.entries.at(kid).present; return Val{0, true, (nin?!f:f)?1:0, -1, TY_BOOL, true};
            }
            Val rhs = bit_or(-1, false);
            if (rhs.cls_idx >= 0) if (int mi = S.classes[rhs.cls_idx].find_method("__contains__"); mi >= 0) {
                Val r = emit_call_to_fid(S.classes[rhs.cls_idx].methods[mi].func_id, {rhs, lhs}, {}, ts, false, -1, TY_BOOL);
                if (nin) { uint8_t dh = E.dst_hw(r.slot, 0); E.emit(OP_NOT_R, dh, E.as_hw(r, 1)); E.commit_dst(r.slot, dh); }
                return r;
            }
            Val r = (rhs.type == TY_DICT) ? E.call_c2(&gsl_bridge_dict_has, rhs, DictFeature::normalize_key(E, lhs), TY_BOOL, ts, true)
                  : (rhs.type == TY_STR || rhs.type == TY_STR8) ? E.call_c2(&gsl_bridge_str_in, StrFeature::promote(E, lhs), StrFeature::promote(E, rhs), TY_BOOL, ts, true)
                  : E.call_c2(&gsl_bridge_list_has, rhs, lhs, TY_BOOL, ts, true);
            if (nin) { uint8_t dh = E.dst_hw(r.slot, 0); E.emit(OP_NOT_R, dh, dh); E.commit_dst(r.slot, dh); }
            return r;
        }
        if (op == Tok::Is) {
            S.advance(); bool n = S.match(Tok::Not); Val rhs = bit_or(-1, false);
            uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), lh = E.as_hw(lhs, 1), rh = E.as_hw(rhs, 2), dh = E.dst_hw(dst, 0);
            if (!rhs.is_const && dh == rh) dh = 0; E.emit(n ? OP_SET_NE : OP_SET_EQ, dh, lh, rh);
            if (IrEmitter::is_hw_slot(dst) && dh != IrEmitter::slot_to_hw(dst)) E.emit(OP_MOV_RR, IrEmitter::slot_to_hw(dst), dh); else E.commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_BOOL, true};
        }
        if (op >= Tok::Eq && op <= Tok::Ge) {
            S.advance(); Val rhs = bit_or(-1, false);
            if (S.peek().type >= Tok::Eq && S.peek().type <= Tok::Ge) return eval_cmp_chain(lhs, op, rhs, ts);
            return eval_single_cmp(lhs, op, rhs, ts);
        }
        return lhs;
    }

    #define BIT_TIER(fname, next_fn, tok_t, op_rr, op_ri, sym_expr) \
    Val fname(int ts = -1, bool tx = false) { \
        bool ho = (S.peek(1).type == tok_t); Val lhs = next_fn(ho ? -1 : ts, ho ? false : tx); \
        while (S.match(tok_t)) { \
            Val rhs = next_fn(-1, false), d_out; \
            if (OopFeature::try_binop(E, lhs, tok_t, rhs, ts, false, d_out)) { lhs = d_out; continue; } \
            if (lhs.is_const && rhs.is_const) { int64_t r = (sym_expr); lhs = Val{0,true,r,-1,TY_INT,r>=0&&r<=0x7FFFFFFFLL}; continue; } \
            bool mr = (S.peek().type == tok_t); uint8_t dst = (!mr && !tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0); \
            if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) { uint8_t lh = E.as_hw(lhs, 0); if (dh != lh) E.emit(OP_MOV_RR, dh, lh); E.emit(op_ri, dh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); E.commit_dst(dst, dh); } \
            else { uint8_t lh = E.as_hw(lhs, 0), rh = E.as_hw(rhs, 1); bool al = (!rhs.is_const && dh == rh); uint8_t w = al ? 0 : dh; if (w != lh) E.emit(OP_MOV_RR, w, lh); E.emit(op_rr, w, rh); if (al && IrEmitter::is_hw_slot(dst)) E.emit(OP_MOV_RR, dh, w); else E.commit_dst(dst, w); } \
            lhs = Val{dst, false, 0, -1, TY_INT, (tok_t==Tok::BitAnd) ? (lhs.u31||(rhs.is_const&&rhs.imm>=0&&rhs.imm<=0x7FFFFFFFLL)) : (lhs.u31&&rhs.u31)}; \
        } \
        return lhs; \
    }
    BIT_TIER(bit_or,  bit_xor,   Tok::BitOr,  OP_OR_RR,  OP_OR_RI32,  lhs.imm | rhs.imm)
    BIT_TIER(bit_xor, bit_and,   Tok::BitXor, OP_XOR_RR, OP_XOR_RI32, lhs.imm ^ rhs.imm)
    BIT_TIER(bit_and, bit_shift, Tok::BitAnd, OP_AND_RR, OP_AND_RI32, lhs.imm & rhs.imm)
    #undef BIT_TIER

    Val bit_shift(int ts = -1, bool tx = false) {
        bool ho = (S.peek(1).type == Tok::Shl || S.peek(1).type == Tok::Shr); Val lhs = additive(ho ? -1 : ts, ho ? false : tx);
        while (S.peek().type == Tok::Shl || S.peek().type == Tok::Shr) {
            Tok op = S.advance().type; Val rhs = additive(-1, false), d_out;
            if (OopFeature::try_binop(E, lhs, op, rhs, ts, false, d_out)) { lhs = d_out; continue; }
            if (lhs.is_const && rhs.is_const) { int64_t r = op==Tok::Shl ? (lhs.imm << (rhs.imm&63)) : (lhs.imm >> (rhs.imm&63)); lhs = Val{0,true,r,-1,TY_INT,r>=0&&r<=0x7FFFFFFFLL}; continue; }
            bool mr = (S.peek().type == Tok::Shl || S.peek().type == Tok::Shr); uint8_t dst = (!mr && !tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0), lh = E.as_hw(lhs, 0);
            if (dh != lh) E.emit(OP_MOV_RR, dh, lh);
            if (rhs.is_const && rhs.imm >= 0 && rhs.imm < 64) E.emit(op==Tok::Shl?OP_SHL_RI8:OP_SAR_RI8, dh, static_cast<uint8_t>(rhs.imm));
            else E.emit(op==Tok::Shl?OP_SHL_RR:OP_SAR_RR, dh, E.as_hw(rhs, 1));
            E.commit_dst(dst, dh); lhs = Val{dst, false, 0, -1, TY_INT, op==Tok::Shr && lhs.u31};
        }
        return lhs;
    }

    Val additive(int ts = -1, bool tx = false) {
        bool ho = (S.peek(1).type == Tok::Plus || S.peek(1).type == Tok::Minus); Val lhs = multiplicative(ho ? -1 : ts, ho ? false : tx);
        while (S.peek().type == Tok::Plus || S.peek().type == Tok::Minus) {
            Tok op = S.advance().type; Val rhs = multiplicative(-1, false); bool mr = (S.peek().type == Tok::Plus || S.peek().type == Tok::Minus);
            Val d_out; if (OopFeature::try_binop(E, lhs, op, rhs, ts, tx, d_out)) { lhs = d_out; continue; }
            if (op == Tok::Plus && lhs.type == TY_LIST && rhs.type == TY_LIST) { lhs = E.call_c2(&gsl_bridge_list_concat, lhs, rhs, TY_LIST, (!mr&&!tx)?ts:-1); continue; }
            if (op == Tok::Plus && (lhs.type==TY_STR || lhs.type==TY_STR8 || rhs.type==TY_STR || rhs.type==TY_STR8)) { lhs = StrFeature::concat(E, lhs, rhs, (!mr&&!tx)?ts:-1); continue; }
            if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                if (lhs.is_const && rhs.is_const) { double a = lhs.type==TY_FLOAT?std::bit_cast<double>(lhs.imm):lhs.imm, b = rhs.type==TY_FLOAT?std::bit_cast<double>(rhs.imm):rhs.imm; lhs = Val{0,true,std::bit_cast<int64_t>(op==Tok::Plus?a+b:a-b),-1,TY_FLOAT}; continue; }
                uint8_t dx = (!mr && tx && ts>=3 && ts<=15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp(), lx = E.as_xmm(lhs, 0), rx = E.as_xmm(rhs, 1), xop = op==Tok::Plus?OP_XADD_RR:OP_XSUB_RR;
                if (dx == lx) E.emit(xop, dx, rx); else if (dx == rx && op == Tok::Plus) E.emit(OP_XADD_RR, dx, lx);
                else if (dx == rx) { E.emit(OP_XMOV_RR, 2, lx); E.emit(OP_XSUB_RR, 2, rx); E.emit(OP_XMOV_RR, dx, 2); } else { E.emit(OP_XMOV_RR, dx, lx); E.emit(xop, dx, rx); }
                lhs = Val{dx, false, 0, -1, TY_FLOAT, false, true}; continue;
            }
            if (lhs.is_const && rhs.is_const) { int64_t r = op==Tok::Plus?(lhs.imm+rhs.imm):(lhs.imm-rhs.imm); lhs = Val{0,true,r,-1,TY_INT,r>=0&&r<=0x7FFFFFFFLL}; continue; }
            uint8_t dst = (!mr && !tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp();
            if (rhs.is_const && rhs.imm >= -128 && rhs.imm <= 127) {
                uint8_t lh = E.as_hw(lhs, 0), dh = E.dst_hw(dst, 0); if (dh != lh) E.emit(OP_MOV_RR, dh, lh);
                E.emit(OP_ADD_RI8, dh, static_cast<uint8_t>(static_cast<int8_t>(op==Tok::Plus?rhs.imm:-rhs.imm))); E.commit_dst(dst, dh);
            } else {
                uint8_t lh = E.as_hw(lhs, 0), rh = E.as_hw(rhs, 1), dh = E.dst_hw(dst, 0);
                if (op == Tok::Plus) { if (dh==lh) E.emit(OP_ADD_RR, dh, rh); else if (dh==rh) E.emit(OP_ADD_RR, dh, lh); else E.emit(OP_ADD3_RR, dh, lh, rh); E.commit_dst(dst, dh); }
                else { bool al = (!rhs.is_const && dh == rh); uint8_t w = al ? 0 : dh; if (w != lh) E.emit(OP_MOV_RR, w, lh); E.emit(OP_SUB_RR, w, rh); if (al && IrEmitter::is_hw_slot(dst)) E.emit(OP_MOV_RR, dh, w); else E.commit_dst(dst, w); }
            }
            lhs = Val{dst, false, 0, -1, TY_INT};
        }
        return lhs;
    }

    Val multiplicative(int ts = -1, bool tx = false) {
        auto is_mul_op = [](Tok t) { return t==Tok::Star||t==Tok::Slash||t==Tok::FloorDiv||t==Tok::Percent; };
        Val lhs = unary(is_mul_op(S.peek(1).type)?-1:ts, is_mul_op(S.peek(1).type)?false:tx);
        while (is_mul_op(S.peek().type)) {
            Tok op = S.advance().type; Val rhs = unary(-1, false); bool mr = is_mul_op(S.peek().type);
            Val d_out; if (OopFeature::try_binop(E, lhs, op, rhs, ts, tx, d_out)) { lhs = d_out; continue; }
            if (op == Tok::Star && lhs.type == TY_LIST) { lhs = E.call_c2(&gsl_bridge_list_repeat, lhs, rhs, TY_LIST, (!mr&&!tx)?ts:-1); continue; }
            if (op == Tok::Star && (lhs.type == TY_STR || lhs.type == TY_STR8)) { lhs = E.call_c2(&gsl_bridge_str_repeat, StrFeature::promote(E, lhs), rhs, TY_STR, (!mr&&!tx)?ts:-1); continue; }
            if (op != Tok::Star && rhs.is_const && ((rhs.type == TY_FLOAT) ? (std::bit_cast<double>(rhs.imm) == 0.0) : (rhs.imm == 0))) {
                E.call_v0(&gsl_bridge_div0); return (op == Tok::Slash) ? Val{0,true,0,-1,TY_FLOAT} : Val{0,true,0,-1,TY_INT,true};
            }
            if (op == Tok::Slash) {
                if (lhs.is_const && rhs.is_const) { double a = lhs.type==TY_FLOAT?std::bit_cast<double>(lhs.imm):lhs.imm, b = rhs.type==TY_FLOAT?std::bit_cast<double>(rhs.imm):rhs.imm; lhs = Val{0,true,std::bit_cast<int64_t>(a/b),-1,TY_FLOAT}; continue; }
                uint8_t dx = (!mr&&tx&&ts>=3&&ts<=15)?static_cast<uint8_t>(ts):E.alloc_xtemp(), lx=E.as_xmm(lhs,0), rx=E.as_xmm(rhs,1);
                if (dx==lx) E.emit(OP_XDIV_RR,dx,rx); else if (dx==rx) {E.emit(OP_XMOV_RR,2,lx);E.emit(OP_XDIV_RR,2,rx);E.emit(OP_XMOV_RR,dx,2);} else {E.emit(OP_XMOV_RR,dx,lx);E.emit(OP_XDIV_RR,dx,rx);}
                lhs = Val{dx,false,0,-1,TY_FLOAT,false,true}; continue;
            }
            if ((lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) && op == Tok::Star) {
                if (lhs.is_const && rhs.is_const) { double a = lhs.type==TY_FLOAT?std::bit_cast<double>(lhs.imm):lhs.imm, b = rhs.type==TY_FLOAT?std::bit_cast<double>(rhs.imm):rhs.imm; lhs = Val{0,true,std::bit_cast<int64_t>(a*b),-1,TY_FLOAT}; continue; }
                uint8_t dx = (!mr&&tx&&ts>=3&&ts<=15)?static_cast<uint8_t>(ts):E.alloc_xtemp(), lx=E.as_xmm(lhs,0), rx=E.as_xmm(rhs,1);
                if (dx==lx) E.emit(OP_XMUL_RR,dx,rx); else if (dx==rx) E.emit(OP_XMUL_RR,dx,lx); else {E.emit(OP_XMOV_RR,dx,lx);E.emit(OP_XMUL_RR,dx,rx);}
                lhs = Val{dx,false,0,-1,TY_FLOAT,false,true}; continue;
            }
            if ((lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) && op == Tok::FloorDiv) {
                uint8_t t = E.alloc_xtemp(); E.emit(OP_XMOV_RR, t, E.as_xmm(lhs,0)); E.emit(OP_XDIV_RR, t, E.as_xmm(rhs,1));
                uint8_t dst = (!mr&&!tx&&ts>=0)?static_cast<uint8_t>(ts):E.alloc_temp(), dh = E.dst_hw(dst,0);
                E.emit(OP_X2GP, 1, t); E.emit(OP_CALL_I64_1, dh, 1, reinterpret_cast<uint64_t>(&gsl_bridge_math_floor)); E.commit_dst(dst, dh);
                lhs = Val{dst, false, 0, -1, TY_INT}; continue;
            }
            if (lhs.is_const && rhs.is_const) {
                int64_t r;
                if (op == Tok::Star) r = lhs.imm * rhs.imm;
                else { int64_t q = lhs.imm / rhs.imm, rem = lhs.imm % rhs.imm; if (rem && ((rem ^ rhs.imm) < 0)) { --q; rem += rhs.imm; } r = (op == Tok::FloorDiv) ? q : rem; }
                lhs = Val{0, true, r, -1, TY_INT, r >= 0 && r <= 0x7FFFFFFFLL}; continue;
            }
            if (rhs.is_const && rhs.imm == 1 && (op == Tok::FloorDiv || op == Tok::Percent)) { if (op == Tok::Percent) lhs = Val{0,true,0,-1,TY_INT,true}; continue; }
            bool ru31 = false; uint8_t dst = (!mr&&!tx&&ts>=0)?static_cast<uint8_t>(ts):E.alloc_temp();
            if (op == Tok::Star) {
                if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) { uint8_t dh = E.dst_hw(dst, 0); E.emit(OP_MUL_RI32, dh, E.as_hw(lhs,0), static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); E.commit_dst(dst, dh); }
                else { uint8_t lh = E.as_hw(lhs,0), rh = E.as_hw(rhs,1), dh = E.dst_hw(dst,0); bool al = (!rhs.is_const && dh == rh); uint8_t w = al ? 0 : dh; if (w != lh) E.emit(OP_MOV_RR, w, lh); E.emit(OP_MUL_RR, w, rh); if (al && IrEmitter::is_hw_slot(dst)) E.emit(OP_MOV_RR, dh, w); else E.commit_dst(dst, w); }
            } else if (op == Tok::Percent && rhs.is_const && rhs.imm >= 2 && rhs.imm < (1LL << 30) && (static_cast<uint32_t>(rhs.imm) & (static_cast<uint32_t>(rhs.imm) - 1)) == 0) {
                uint32_t C = static_cast<uint32_t>(rhs.imm); uint8_t lh = E.as_hw(lhs, 1), dh = E.dst_hw(dst, 1);
                if (lhs.u31) { E.emit(OP_MOD_POW2_U32_FAST, dh, lh, C - 1u); ru31 = true; } else E.emit(OP_MOD_POW2_U32, dh, lh, C - 1u, C);
                E.commit_dst(dst, dh);
            } else if (rhs.is_const && rhs.imm >= 3 && rhs.imm < (1LL << 30) && (static_cast<uint32_t>(rhs.imm) & (static_cast<uint32_t>(rhs.imm) - 1)) != 0) {
                uint32_t C = static_cast<uint32_t>(rhs.imm), k = 32u + static_cast<uint32_t>(std::bit_width(C) - 1), M = static_cast<uint32_t>(((1ULL << k) + C - 1ULL) / C);
                uint8_t lh = E.as_hw(lhs, 1), dh = E.dst_hw(dst, 1);
                if (lhs.u31) { ru31 = true; if (op==Tok::Percent && dh==lh && IrEmitter::is_hw_slot(dst)) E.emit(OP_MOD_CONST_INPLACE_FAST, lh, C, M, k); else { E.emit(op==Tok::FloorDiv?OP_DIV_CONST_U32_FAST:OP_MOD_CONST_U32_FAST, dh, lh, C, M, k); E.commit_dst(dst, dh); } }
                else { if (op==Tok::Percent && dh==lh && IrEmitter::is_hw_slot(dst)) E.emit(OP_MOD_CONST_INPLACE, lh, C, M, k); else { E.emit(op==Tok::FloorDiv?OP_DIV_CONST_U32:OP_MOD_CONST_U32, dh, lh, C, M, k); E.commit_dst(dst, dh); } }
            } else if (lhs.u31 && (rhs.u31 || (rhs.is_const && rhs.imm > 0))) {
                uint8_t dh = E.dst_hw(dst, 1); E.emit(op==Tok::FloorDiv?OP_DIV_RR:OP_MOD_RR, dh, E.as_hw(lhs,0), E.as_hw(rhs,1)); E.commit_dst(dst, dh); ru31 = true;
            } else {
                lhs = E.call_c2(op==Tok::FloorDiv?&gsl_bridge_py_floordiv:&gsl_bridge_py_mod, lhs, rhs, TY_INT, (!mr&&!tx)?ts:-1); continue;
            }
            lhs = Val{dst, false, 0, -1, TY_INT, ru31};
        }
        return lhs;
    }

    Val unary(int ts = -1, bool tx = false) {
        if (S.match(Tok::Minus)) {
            Val in = unary(-1, false), d_out; if (OopFeature::try_unary(E, in, "__neg__", ts, tx, d_out)) return d_out;
            if (in.type == TY_FLOAT) {
                if (in.is_const) return Val{0,true,std::bit_cast<int64_t>(-std::bit_cast<double>(in.imm)),-1,TY_FLOAT};
                uint8_t dx = (tx&&ts>=3&&ts<=15)?static_cast<uint8_t>(ts):E.alloc_xtemp(); E.emit(OP_XNEG_R, dx, E.as_xmm(in, 1)); return Val{dx,false,0,-1,TY_FLOAT,false,true};
            }
            if (in.is_const) { int64_t r = -in.imm; return Val{0,true,r,-1,TY_INT,r>=0&&r<=0x7FFFFFFFLL}; }
            uint8_t dst = (!tx&&ts>=0)?static_cast<uint8_t>(ts):E.alloc_temp(), dh = E.dst_hw(dst,0); E.emit(OP_NEG_R, dh, E.as_hw(in,1)); E.commit_dst(dst,dh); return Val{dst,false,0,-1,TY_INT};
        }
        if (S.match(Tok::Plus)) { Val in = unary(ts, tx), d_out; return OopFeature::try_unary(E, in, "__pos__", ts, tx, d_out) ? d_out : in; }
        if (S.match(Tok::BitNot)) {
            Val in = unary(-1, false), d_out; if (OopFeature::try_unary(E, in, "__invert__", ts, tx, d_out)) return d_out;
            if (in.is_const) return Val{0, true, ~in.imm, -1, TY_INT};
            uint8_t dst = (!tx&&ts>=0)?static_cast<uint8_t>(ts):E.alloc_temp(), dh = E.dst_hw(dst,0); E.emit(OP_BNOT_R, dh, E.as_hw(in,1)); E.commit_dst(dst,dh); return Val{dst,false,0,-1,TY_INT};
        }
        return power(ts, tx);
    }

    Val power(int ts = -1, bool tx = false) {
        Val lhs = postfix(tx ? -1 : ts, tx);
        if (S.match(Tok::Pow)) {
            Val rhs = unary(-1, false), d_out; if (OopFeature::try_binop(E, lhs, Tok::Pow, rhs, ts, tx, d_out)) return d_out;
            if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT || (rhs.is_const && rhs.imm < 0)) {
                Val fa = E.promote_float(lhs), fb = E.promote_float(rhs);
                if (fa.is_const && fb.is_const) return Val{0,true,std::bit_cast<int64_t>(std::pow(std::bit_cast<double>(fa.imm),std::bit_cast<double>(fb.imm))),-1,TY_FLOAT};
                if (fb.is_const && std::bit_cast<double>(fb.imm) == 2.0) { uint8_t dx=(tx&&ts>=3&&ts<=15)?static_cast<uint8_t>(ts):E.alloc_xtemp(); E.emit(OP_XMOV_RR,dx,E.as_xmm(fa,0)); E.emit(OP_XMUL_RR,dx,dx); return Val{dx,false,0,-1,TY_FLOAT,false,true}; }
                if (fb.is_const && std::bit_cast<double>(fb.imm) == 0.5) { uint8_t dx=(tx&&ts>=3&&ts<=15)?static_cast<uint8_t>(ts):E.alloc_xtemp(); E.emit(OP_XSQRT_R,dx,E.as_xmm(fa,0)); return Val{dx,false,0,-1,TY_FLOAT,false,true}; }
                return E.call_f2(&gsl_bridge_pow_f64, fa, fb, ts, tx);
            }
            if (lhs.is_const && rhs.is_const) { int64_t r = gsl_bridge_ipow(lhs.imm, rhs.imm); return Val{0,true,r,-1,TY_INT,r>=0&&r<=0x7FFFFFFFLL}; }
            if (rhs.is_const) { if (!rhs.imm) return Val{0,true,1,-1,TY_INT,true}; if (rhs.imm == 1) return lhs; }
            return E.call_c2(&gsl_bridge_ipow, lhs, rhs, TY_INT, (!tx)?ts:-1);
        }
        return lhs;
    }

    Val postfix(int ts = -1, bool tx = false) {
        S.last_expr_ident.clear();
        if (S.peek().type == Tok::Ident && S.module_aliases.count(S.peek().text) && S.peek(1).type == Tok::Dot) {
            std::string_view al = S.advance().text; S.advance(); std::string_view mem = S.advance().text;
            const ModuleInfo& mi = S.modules[S.module_aliases.at(al)];
            if (mi.is_native) {
                if (auto* nl = NativeLibRegistry::find(mi.name)) {
                    Val cv; if (S.peek().type != Tok::LParen && nl->get_const(mem, cv)) return cv;
                    if (S.match(Tok::LParen)) { std::vector<Val> args; while (S.peek().type!=Tok::RParen&&S.peek().type!=Tok::Eof) { args.push_back(expr()); S.match(Tok::Comma); } S.match(Tok::RParen); return nl->emit_call(E, mem, args, ts, false); }
                }
                return Val{0, true, 0};
            }
            if (S.match(Tok::LParen)) {
                std::vector<Val> pa; std::vector<std::pair<std::string, Val>> kw;
                while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) {
                    if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::Assign) { std::string kn(S.advance().text); S.advance(); kw.push_back({std::move(kn), expr()}); }
                    else pa.push_back(expr());
                    S.match(Tok::Comma);
                }
                S.match(Tok::RParen);
                if (const int* cp = mi.classes.find_ptr(mem)) return OopFeature::instantiate(E, *cp, pa, kw, ts);
                if (const size_t* fp = mi.funcs.find_ptr(mem)) return emit_call_to_fid(*fp, pa, kw, ts, false, -1, TY_INT);
            } else if (const uint8_t* vp = mi.var_slots.find_ptr(mem)) {
                ValType vt = mi.var_types.count(mem) ? mi.var_types.at(mem) : TY_INT; int vc = mi.var_cls.count(mem) ? mi.var_cls.at(mem) : -1;
                uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
                E.emit(OP_LOAD_PTR_OFF, dh, E.as_hw(Val{0,true,reinterpret_cast<int64_t>(mi.mod_ctx)}, 1), *vp);
                if (vt == TY_FLOAT) { uint8_t dx = E.alloc_xtemp(); E.emit(OP_GP2X, dx, dh); return Val{dx,false,0,-1,TY_FLOAT,false,true}; }
                E.commit_dst(dst, dh); return Val{dst, false, 0, vc, vt};
            }
        }

        Val cv = primary(ts, tx); std::string ci = S.last_expr_ident;
        while (S.peek().type == Tok::Dot || S.peek().type == Tok::LBracket) {
            if (S.match(Tok::Dot)) {
                std::string_view mem = S.advance().text;
                if (S.match(Tok::LParen)) { cv = emit_method_call(cv, ci, mem, ts); ci.clear(); }
                else if (S.match(Tok::LBracket)) {
                    Val idx = expr(); S.match(Tok::RBracket);
                    if (int fi = (cv.cls_idx >= 0) ? S.classes[cv.cls_idx].find_field(mem) : -1; fi >= 0) {
                        const auto& fld = S.classes[cv.cls_idx].fields[fi];
                        uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), ph = E.as_hw(cv, 0), dh = E.dst_hw(dst, 0);
                        if (fld.kind == FLD_PBIT_ARR) {
                            uint64_t m = fld.bit_cnt >= 64 ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
                            if (idx.is_const) E.emit(OP_GET_BIT_CONST, dh, ph, fld.slot_off, static_cast<uint8_t>(fld.bit_pos+idx.imm*fld.bit_cnt), m);
                            else E.emit(OP_PBIT_GET, dh, ph, E.as_hw(idx, 1), static_cast<uint64_t>(fld.bit_pos)|(static_cast<uint64_t>(fld.bit_cnt)<<8)|(static_cast<uint64_t>(fld.slot_off)<<16), m);
                        } else if (fld.kind == FLD_ARR) {
                            uint8_t br = E.alloc_temp(), bh = E.dst_hw(br, 0); if (bh != ph) E.emit(OP_MOV_RR, bh, ph);
                            if (fld.slot_off) E.emit(OP_ADD_RI32, bh, static_cast<uint32_t>(fld.slot_off * 8));
                            E.emit(OP_ARR_GET, dh, bh, E.as_hw(idx, 1));
                        } else E.emit(OP_PTR_ARR_GET, dh, ph, fld.slot_off, E.as_hw(idx, 1));
                        E.commit_dst(dst, dh); cv = OopFeature::bias_add(E, Val{dst,false,0,-1}, fld.bias, TY_INT);
                    }
                    ci.clear();
                } else { cv = OopFeature::get_attr(E, cv, mem, ts); ci.clear(); }
            } else if (S.match(Tok::LBracket)) {
                if (!ci.empty() && S.ctx().unrolled_dicts.count(ci)) {
                    std::string kid; Val kv; DictFeature::parse_const_key(S.toks, S.cur, kid, kv); S.match(Tok::RBracket);
                    const auto& ud = S.ctx().unrolled_dicts.at(ci); const UnrolledDictEntry* ent = ud.entries.find_ptr(kid);
                    if (!ent || !ent->present) { E.warn("[Geemeth Warning] KeyError: key '" + kid + "' not found in dict"); cv = Val{0,true,0,-1,TY_INT,true}; }
                    else cv = Val{ent->slot, false, 0, -1, ent->type, !ent->is_xmm && S.ctx().slot_u31[ent->slot], ent->is_xmm};
                    ci.clear(); continue;
                }
                bool is_sl = false; Val stv{0,true,0}, env{0,true,INT64_MAX};
                if (S.match(Tok::Colon)) { is_sl = true; if (S.peek().type != Tok::RBracket) env = expr(); S.match(Tok::RBracket); }
                else { stv = expr(); if (S.match(Tok::Colon)) { is_sl = true; if (S.peek().type != Tok::RBracket) env = expr(); S.match(Tok::RBracket); } else S.match(Tok::RBracket); }
                if (is_sl) {
                    cv = (cv.type == TY_STR || cv.type == TY_STR8) ? StrFeature::slice(E, cv, stv, env, ts) : E.call_c3(&gsl_bridge_list_slice, cv, stv, env, TY_LIST, ts);
                    ci.clear(); continue;
                }
                Val idx = stv;
                if (cv.cls_idx >= 0) if (int mi = S.classes[cv.cls_idx].find_method("__getitem__"); mi >= 0) {
                    const auto& m = S.classes[cv.cls_idx].methods[mi];
                    cv = emit_call_to_fid(m.func_id, {cv, idx}, {}, ts, false, m.ret_cls, m.ret_type); ci.clear(); continue;
                }
                if (cv.type == TY_DICT) {
                    idx = DictFeature::normalize_key(E, idx);
                    ValType dv = (!ci.empty() && S.ctx().dict_val_types.count(ci)) ? S.ctx().dict_val_types.at(ci) : TY_INT;
                    Val r = E.call_c2(&gsl_bridge_dict_get, cv, idx, dv, ts);
                    if (dv == TY_FLOAT) { uint8_t dx = E.alloc_xtemp(); E.emit(OP_GP2X, dx, E.as_hw(r, 0)); cv = Val{dx,false,0,-1,TY_FLOAT,false,true}; }
                    else cv = r;
                } else if (cv.type == TY_STR8 || cv.type == TY_STR) cv = StrFeature::at(E, cv, idx, ts);
                else cv = ListFeature::get_item(E, cv, ci, idx, ts, tx);
                ci.clear();
            }
        }
        return cv;
    }

    Val primary(int ts = -1, bool tx = false) {
        if (S.match(Tok::True))  return Val{0,true,1,-1,TY_BOOL,true};
        if (S.match(Tok::False)) return Val{0,true,0,-1,TY_BOOL,true};
        if (S.match(Tok::None))  return Val{0,true,0,-1,TY_NONE,true};
        if (S.peek().type == Tok::IntLit)   { int64_t v = S.advance().val; return Val{0,true,v,-1,TY_INT,v>=0&&v<=0x7FFFFFFFLL}; }
        if (S.peek().type == Tok::FloatLit) return Val{0,true,S.advance().val,-1,TY_FLOAT};
        if (S.peek().type == Tok::StrLit)   return StrFeature::literal(E, S.advance().text, (!tx)?ts:-1);
        if (S.match(Tok::Super)) {
            S.match(Tok::LParen); S.match(Tok::RParen); S.match(Tok::Dot); std::string_view mn = S.advance().text; S.match(Tok::LParen);
            std::vector<Val> a; while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) { a.push_back(expr()); S.match(Tok::Comma); } S.match(Tok::RParen);
            int pc = (S.ctx().self_cls >= 0) ? S.classes[S.ctx().self_cls].parent_cls : -1;
            if (pc >= 0) if (int mi = S.classes[pc].find_method(mn); mi >= 0) {
                const auto& m = S.classes[pc].methods[mi]; std::vector<Val> full{Val{E.get_var("self"),false,0,pc}};
                full.insert(full.end(), a.begin(), a.end()); return emit_call_to_fid(m.func_id, full, {}, ts, tx, m.ret_cls, m.ret_type);
            }
            return Val{0,true,0,-1,TY_NONE,true};
        }
        if (S.match(Tok::LBrace))   return DictFeature::literal(E, (!tx)?ts:-1);
        if (S.match(Tok::LBracket)) return ListFeature::literal_or_comp(E, (!tx)?ts:-1);
        if (S.match(Tok::Len))      return BuiltinsFeature::compile_len(E, (!tx)?ts:-1);
        if (S.match(Tok::StrCast))  { S.match(Tok::LParen); if (S.match(Tok::RParen)) return Val{0,true,0,-1,TY_STR8}; Val in = expr(); S.match(Tok::RParen); return StrFeature::promote(E, in); }
        if (S.match(Tok::IntCast))  return BuiltinsFeature::compile_int_cast(E, (!tx)?ts:-1);
        if (S.match(Tok::FloatCast))return BuiltinsFeature::compile_float_cast(E, ts, tx);
        if (S.match(Tok::Input))    { S.match(Tok::LParen); BuiltinsFeature::emit_prompt(E); S.match(Tok::RParen); return E.call_c0(&gsl_bridge_input_str, TY_STR, (!tx)?ts:-1); }

        if (S.peek().type == Tok::Ident) {
            std::string nm(S.advance().text);
            if (const auto* imp = S.imported_symbols.find_ptr(nm)) {
                const auto& mi = S.modules[imp->first];
                if (mi.is_native) if (auto* nl = NativeLibRegistry::find(mi.name)) {
                    Val cv; if (S.peek().type != Tok::LParen && nl->get_const(imp->second, cv)) return cv;
                    if (S.match(Tok::LParen)) { std::vector<Val> a; while (S.peek().type!=Tok::RParen&&S.peek().type!=Tok::Eof) { a.push_back(expr()); S.match(Tok::Comma); } S.match(Tok::RParen); return nl->emit_call(E, imp->second, a, ts, tx); }
                }
            }
            if (S.match(Tok::LParen)) {
                bool no_live = (S.ctx().next_temp_slot == 128 && S.ctx().next_xmm_temp == 3);
                std::vector<Val> pa; std::vector<std::pair<std::string, Val>> kw;
                while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) {
                    if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::Assign) { std::string kn(S.advance().text); S.advance(); kw.push_back({std::move(kn), expr()}); }
                    else pa.push_back(expr());
                    S.match(Tok::Comma);
                }
                S.match(Tok::RParen);
                Val bout; if (kw.empty() && BuiltinsFeature::try_call(E, nm, pa, ts, tx, bout)) return bout;
                if (int ci = E.find_class(nm); ci >= 0) return OopFeature::instantiate(E, ci, pa, kw, (!tx)?ts:-1);
                if (const size_t* fp = S.func_ids.find_ptr(nm)) {
                    int rc = S.func_ret_cls.count(nm) ? S.func_ret_cls.at(nm) : -1; ValType rt = S.func_ret_type.count(nm) ? S.func_ret_type.at(nm) : TY_INT;
                    bool prev_nl = S.next_call_no_live_temps; S.next_call_no_live_temps = no_live;
                    Val res = emit_call_to_fid(*fp, pa, kw, ts, tx, rc, rt);
                    S.next_call_no_live_temps = prev_nl;
                    return res;
                }
                if (S.ctx().var_defined.count(nm) && S.ctx().var_cls.count(nm)) {
                    int vc = S.ctx().var_cls.at(nm);
                    if (int cmi = S.classes[vc].find_method("__call__"); cmi >= 0) {
                        const auto& m = S.classes[vc].methods[cmi]; std::vector<Val> full{Val{E.get_var(nm),false,0,vc}};
                        full.insert(full.end(), pa.begin(), pa.end()); return emit_call_to_fid(m.func_id, full, kw, ts, tx, m.ret_cls, m.ret_type);
                    }
                }
                E.warn("[Geemeth Warning] NameError: function '" + nm + "' is not defined"); return Val{0,true,0,-1,TY_INT,true};
            }
            S.last_expr_ident = nm;
            if (!S.ctx().var_defined.count(nm)) { E.warn_undef(nm); return Val{0,true,0,-1,TY_INT,true}; }
            ValType vty = S.ctx().var_types.count(nm) ? S.ctx().var_types.at(nm) : TY_INT;
            if (vty == TY_FLOAT) { auto [xs, xr] = E.get_xmm_var(nm); return Val{xs,false,0,-1,TY_FLOAT,false,xr}; }
            uint8_t vs = E.get_var(nm); int vc = S.ctx().var_cls.count(nm) ? S.ctx().var_cls.at(nm) : -1;
            return Val{vs, false, 0, vc, vty, S.ctx().slot_u31[vs]};
        }
        if (S.match(Tok::LParen)) {
            if (S.match(Tok::RParen)) return ListFeature::build_from_vals(E, {}, (!tx)?ts:-1, true);
            Val first = expr(-1, false);
            if (S.match(Tok::Comma)) {
                std::vector<Val> els{first};
                while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) { els.push_back(expr()); if (!S.match(Tok::Comma)) break; }
                S.match(Tok::RParen); return ListFeature::build_from_vals(E, els, (!tx)?ts:-1, true);
            }
            S.match(Tok::RParen); return first;
        }
        S.advance(); return Val{0, true, 0, -1, TY_INT, true};
    }

public:
    Compiler(std::string_view source, std::string base_dir = ".") {
        S.script_dir = std::move(base_dir);
        S.toks = Lexer(source, S.lex_arena).tokenize();
        S.funcs.emplace_back(); S.func_params.resize(1); S.ctx_stack.push_back(FuncContext{0});
        S.cb_expr        = [](CompilerState& st, int ts, bool tx) -> Val { return reinterpret_cast<Compiler*>(&st)->expr(ts, tx); };
        S.cb_cond_jump   = [](CompilerState& st, bool jt, uint32_t t) -> uint32_t { return reinterpret_cast<Compiler*>(&st)->compile_cond_jump(jt, t); };
        S.cb_block       = [](CompilerState& st) { reinterpret_cast<Compiler*>(&st)->compile_block(); };
        S.cb_def         = [](CompilerState& st, int oc) { reinterpret_cast<Compiler*>(&st)->compile_def(oc); };
        S.cb_call_fid    = [](CompilerState& st, size_t f, const auto& p, const auto& k, int ts, bool tx, int rc, ValType rt) -> Val { return reinterpret_cast<Compiler*>(&st)->emit_call_to_fid(f,p,k,ts,tx,rc,rt); };
        S.cb_promote_str = [](CompilerState& st, Val v) -> Val { Compiler* c = reinterpret_cast<Compiler*>(&st); return StrFeature::promote(c->E, v); };
        S.cb_method      = [](CompilerState& st, Val o, std::string_view on, std::string_view m, int ts) -> Val { return reinterpret_cast<Compiler*>(&st)->emit_method_call(o, on, m, ts); };
        S.cb_dict_to_str = &gsl_bridge_dict_to_str;
        S.cb_list_to_str = &gsl_bridge_list_to_str;
    }

    const std::vector<FunctionUnit>& funcs() const noexcept { return S.funcs; }

    void compile(ExecutionEngine& engine) {
        S.engine_ptr = &engine; engine.ensure_fn_slot(0);
        auto& c0 = S.ctx_stack[0];
        c0.var_slots["__name__"] = IrEmitter::alloc_slot_from(c0); c0.var_defined.insert("__name__"); c0.var_types["__name__"] = TY_STR8;
        E.pre_alloc_hot(c0, 0, true);
        E.store_val(c0.var_slots["__name__"], Val{0, true, IrEmitter::pack_str8("__main__"), -1, TY_STR8});
        S.skip_newlines(); while (S.peek().type != Tok::Eof) { statement(); S.skip_newlines(); }
        E.emit(OP_RET_VOID);
    }
};

} // namespace Geemeth