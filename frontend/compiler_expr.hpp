#pragma once
#include "compiler_stmt.hpp"

namespace Geemeth {

class CompilerExpr : public CompilerStmt {
protected:
    static inline ptrdiff_t s_state_off = 0;

    static CompilerExpr* from_state(CompilerState& st) noexcept {
        return reinterpret_cast<CompilerExpr*>(reinterpret_cast<char*>(&st) - s_state_off);
    }

    Val compile_dict_comp(int ts) {
        size_t scan = S.cur, colon_pos = 0, for_pos = 0; int bd = 1;
        while (scan < S.toks.size() && bd > 0) {
            Tok st = S.toks[scan].type;
            if (st == Tok::LBrace || st == Tok::LParen || st == Tok::LBracket) ++bd;
            else if (st == Tok::RBrace || st == Tok::RParen || st == Tok::RBracket) --bd;
            else if (bd == 1 && st == Tok::Colon && !colon_pos) colon_pos = scan;
            else if (bd == 1 && st == Tok::For && !for_pos) for_pos = scan;
            ++scan;
        }
        size_t rbp = scan ? scan - 1 : scan, kpos = S.cur, vpos = colon_pos + 1;
        S.cur = for_pos + 1;
        std::string lvar(S.advance().text); S.match(Tok::In);
        uint8_t ds = E.alloc_hidden();
        Val res = E.call_c1(&gsl_bridge_dict_alloc, Val{0,true,0}, TY_DICT, ds);
        bool had = S.ctx().var_defined.count(lvar);
        ValType pvty = S.ctx().var_types.count(lvar) ? S.ctx().var_types.at(lvar) : TY_INT;
        uint8_t rv = E.get_var(lvar); S.ctx().var_defined.insert(lvar);
        if (S.match(Tok::Range)) {
            S.match(Tok::LParen); Val e1 = expr(), st{0,true,0,-1,TY_INT,true}, sp;
            if (S.match(Tok::Comma)) { st = e1; sp = expr(); } else sp = e1;
            S.match(Tok::RParen); S.ctx().var_types[lvar] = TY_INT;
            bool has_if = S.match(Tok::If); size_t cpos = S.cur;
            E.store_val(rv, st); uint8_t ss = E.alloc_hidden(); E.store_val(ss, sp);
            uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{rv,false,0},0), E.as_hw(Val{ss,false,0},1), 0);
            uint32_t lb = static_cast<uint32_t>(S.lines().size()), sj = 0;
            if (has_if) { S.cur = cpos; sj = compile_cond_jump(false, 0); }
            S.cur = kpos; Val kv = DictFeature::normalize_key(E, expr());
            S.cur = vpos; Val vv = expr();
            E.call_c3(&gsl_bridge_dict_set, res, kv, vv, TY_NONE);
            if (has_if) E.patch_jmp(sj, static_cast<uint32_t>(S.lines().size()));
            if (IrEmitter::is_hw_slot(rv)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(rv), 1); else E.emit(OP_ADD_MEM_I8, rv, 1);
            E.emit(OP_CMP_JL, E.as_hw(Val{rv,false,0},0), E.as_hw(Val{ss,false,0},1), lb);
            E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size())); E.free_hidden(ss);
        } else {
            Val iv = expr(); ValType ety = TY_INT;
            if (iv.type == TY_STR) { iv = E.call_c1(&gsl_bridge_str_chars, iv, TY_LIST); ety = TY_STR8; }
            else if (iv.type == TY_STR8) { iv = E.call_c1(&gsl_bridge_str8_chars, iv, TY_LIST); ety = TY_STR8; }
            S.ctx().var_types[lvar] = ety;
            bool has_if = S.match(Tok::If); size_t cpos = S.cur;
            uint8_t as = E.alloc_hidden(), is = E.alloc_hidden(), ls = E.alloc_hidden();
            E.store_val(as, iv); E.store_val(is, Val{0,true,0});
            uint8_t lh = E.dst_hw(ls, 0); E.emit(OP_LEN_ARR, lh, E.as_hw(Val{as,false,0},1)); E.commit_dst(ls, lh);
            uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{is,false,0},0), E.as_hw(Val{ls,false,0},1), 0);
            uint32_t lb = static_cast<uint32_t>(S.lines().size()), sj = 0;
            uint8_t vh = E.dst_hw(rv, 0); E.emit(OP_ARR_GET, vh, E.as_hw(Val{as,false,0},0), E.as_hw(Val{is,false,0},1)); E.commit_dst(rv, vh);
            if (has_if) { S.cur = cpos; sj = compile_cond_jump(false, 0); }
            S.cur = kpos; Val kv = DictFeature::normalize_key(E, expr());
            S.cur = vpos; Val vv = expr();
            E.call_c3(&gsl_bridge_dict_set, res, kv, vv, TY_NONE);
            if (has_if) E.patch_jmp(sj, static_cast<uint32_t>(S.lines().size()));
            if (IrEmitter::is_hw_slot(is)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(is), 1); else E.emit(OP_ADD_MEM_I8, is, 1);
            E.emit(OP_CMP_JL, E.as_hw(Val{is,false,0},0), E.as_hw(Val{ls,false,0},1), lb);
            E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
            E.free_hidden(ls); E.free_hidden(is); E.free_hidden(as);
        }
        if (!had) S.ctx().var_defined.erase(lvar); else S.ctx().var_types[lvar] = pvty;
        S.cur = rbp + 1;
        uint8_t out_s = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp();
        E.store_val(out_s, res); E.free_hidden(ds);
        return Val{out_s, false, 0, -1, TY_DICT};
    }

    uint32_t compile_cond_jump(bool jt, uint32_t tgt) override {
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
                    : (rhs.type == TY_SET)  ? E.call_c2(&gsl_bridge_dict_has, rhs, SetFeature::normalize_elem(E, lhs), TY_BOOL)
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
        if (lhs.type == TY_DICT || lhs.type == TY_SET) lhs = E.call_c1(&gsl_bridge_dict_len, lhs, TY_INT);
        else if (lhs.type == TY_LIST) { uint8_t d = E.alloc_temp(), dh = E.dst_hw(d, 0); E.emit(OP_LEN_ARR, dh, E.as_hw(lhs, 1)); E.commit_dst(d, dh); lhs = Val{d,false,0,-1,TY_INT}; }
        if (lhs.type == TY_FLOAT) return E.emit(jt ? OP_XTEST_JNZ : OP_XTEST_JZ, E.as_xmm(lhs, 1), tgt);
        return E.emit(jt ? OP_TEST_JNZ : OP_TEST_JZ, E.as_hw(lhs, 0), tgt);
    }

    Val expr(int ts = -1, bool tx = false) override { return ternary(ts, tx); }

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
        Val lhs = logic_and(-1, tx);
        while (S.match(Tok::Or)) {
            uint8_t acc = E.alloc_hidden(); E.store_val(acc, lhs);
            uint32_t jt = E.emit(lhs.type==TY_FLOAT?OP_FTEST_JNZ:OP_TEST_JNZ, E.as_hw(Val{acc,false,0}, 0), 0);
            Val rhs = logic_and(-1, false); E.store_val(acc, rhs); E.patch_jmp(jt, static_cast<uint32_t>(S.lines().size()));
            uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp();
            E.store_val(dst, Val{acc,false,0}); E.free_hidden(acc);
            lhs = Val{dst, false, 0, -1, rhs.type, lhs.u31 && rhs.u31};
        }
        return lhs;
    }

    Val logic_and(int ts = -1, bool tx = false) {
        Val lhs = logic_not(-1);
        while (S.match(Tok::And)) {
            uint8_t acc = E.alloc_hidden(); E.store_val(acc, lhs);
            uint32_t jf = E.emit(lhs.type==TY_FLOAT?OP_FTEST_JZ:OP_TEST_JZ, E.as_hw(Val{acc,false,0}, 0), 0);
            Val rhs = logic_not(-1); E.store_val(acc, rhs); E.patch_jmp(jf, static_cast<uint32_t>(S.lines().size()));
            uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp();
            E.store_val(dst, Val{acc,false,0}); E.free_hidden(acc);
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

    Val comparison(int ts = -1) override {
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
                  : (rhs.type == TY_SET)  ? E.call_c2(&gsl_bridge_dict_has, rhs, SetFeature::normalize_elem(E, lhs), TY_BOOL, ts, true)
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

    #define BIT_TIER(fname, next_fn, tok_t, op_rr, op_ri, sym_expr, set_fn) \
    Val fname(int ts = -1, bool tx = false) { \
        bool ho = (S.peek(1).type == tok_t); Val lhs = next_fn(ho ? -1 : ts, ho ? false : tx); \
        while (S.match(tok_t)) { \
            Val rhs = next_fn(-1, false), d_out; \
            if (OopFeature::try_binop(E, lhs, tok_t, rhs, ts, false, d_out)) { lhs = d_out; continue; } \
            if (lhs.type == TY_SET && rhs.type == TY_SET) { lhs = E.call_c2(&set_fn, lhs, rhs, TY_SET, ts); continue; } \
            if (lhs.is_const && rhs.is_const) { int64_t r = (sym_expr); lhs = Val{0,true,r,-1,TY_INT,r>=0&&r<=0x7FFFFFFFLL}; continue; } \
            bool mr = (S.peek().type == tok_t); uint8_t dst = (!mr && !tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0); \
            if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) { uint8_t lh = E.as_hw(lhs, 0); if (dh != lh) E.emit(OP_MOV_RR, dh, lh); E.emit(op_ri, dh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); E.commit_dst(dst, dh); } \
            else { uint8_t lh = E.as_hw(lhs, 0), rh = E.as_hw(rhs, 1); bool al = (!rhs.is_const && dh == rh); uint8_t w = al ? 0 : dh; if (w != lh) E.emit(OP_MOV_RR, w, lh); E.emit(op_rr, w, rh); if (al && IrEmitter::is_hw_slot(dst)) E.emit(OP_MOV_RR, dh, w); else E.commit_dst(dst, w); } \
            lhs = Val{dst, false, 0, -1, TY_INT, (tok_t==Tok::BitAnd) ? (lhs.u31||(rhs.is_const&&rhs.imm>=0&&rhs.imm<=0x7FFFFFFFLL)) : (lhs.u31&&rhs.u31)}; \
        } \
        return lhs; \
    }
    Val bit_or(int ts = -1, bool tx = false) override { return bit_or_impl(ts, tx); }
    BIT_TIER(bit_or_impl, bit_xor,   Tok::BitOr,  OP_OR_RR,  OP_OR_RI32,  lhs.imm | rhs.imm, gsl_bridge_set_union)
    BIT_TIER(bit_xor,     bit_and,   Tok::BitXor, OP_XOR_RR, OP_XOR_RI32, lhs.imm ^ rhs.imm, gsl_bridge_set_symdiff)
    BIT_TIER(bit_and,     bit_shift, Tok::BitAnd, OP_AND_RR, OP_AND_RI32, lhs.imm & rhs.imm, gsl_bridge_set_inter)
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
            if (op == Tok::Minus && lhs.type == TY_SET && rhs.type == TY_SET) { lhs = E.call_c2(&gsl_bridge_set_diff, lhs, rhs, TY_SET, (!mr&&!tx)?ts:-1); continue; }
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
                return E.call_f2(static_cast<double(*)(double,double)>(&std::pow), fa, fb, ts, tx);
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
                if (S.peek().type == Tok::Dot) {
                    std::string sub_mod = mi.name + "." + std::string(mem);
                    if (auto* snl = NativeLibRegistry::find(sub_mod)) {
                        S.advance(); std::string_view smem = S.advance().text; Val cv;
                        if (S.peek().type != Tok::LParen && snl->get_const(smem, cv)) return cv;
                        if (S.peek().type != Tok::LParen && snl->emit_prop && snl->emit_prop(E, smem, ts, cv)) return cv;
                        if (S.match(Tok::LParen)) { std::vector<Val> args; while (S.peek().type!=Tok::RParen&&S.peek().type!=Tok::Eof) { args.push_back(expr()); S.match(Tok::Comma); } S.match(Tok::RParen); return snl->emit_call(E, smem, args, ts, tx); }
                    }
                }
                if (auto* nl = NativeLibRegistry::find(mi.name)) {
                    Val cv;
                    if (S.peek().type != Tok::LParen && nl->get_const(mem, cv)) return cv;
                    if (S.peek().type != Tok::LParen && nl->emit_prop && nl->emit_prop(E, mem, ts, cv)) return cv;
                    if (S.match(Tok::LParen)) { std::vector<Val> args; while (S.peek().type!=Tok::RParen&&S.peek().type!=Tok::Eof) { args.push_back(expr()); S.match(Tok::Comma); } S.match(Tok::RParen); return nl->emit_call(E, mem, args, ts, tx); }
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
        if (S.peek().type == Tok::Ident && !S.ctx().var_defined.count(S.peek().text) && S.peek(1).type == Tok::Dot) {
            if (int ci = E.find_class(S.peek().text); ci >= 0) {
                S.advance(); S.advance(); std::string_view mem = S.advance().text;
                if (const Val* av = S.classes[ci].class_attrs.find_ptr(mem)) return *av;
                return Val{0, true, 0, -1, TY_INT, true};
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
                bool is_sl = false; Val stv{0,true,INT64_MIN}, env{0,true,INT64_MIN}, stepv{0,true,1};
                if (S.match(Tok::Colon)) {
                    is_sl = true;
                    if (S.peek().type != Tok::Colon && S.peek().type != Tok::RBracket) env = expr();
                    if (S.match(Tok::Colon) && S.peek().type != Tok::RBracket) stepv = expr();
                    S.match(Tok::RBracket);
                } else {
                    stv = expr();
                    if (S.match(Tok::Colon)) {
                        is_sl = true;
                        if (S.peek().type != Tok::Colon && S.peek().type != Tok::RBracket) env = expr();
                        if (S.match(Tok::Colon) && S.peek().type != Tok::RBracket) stepv = expr();
                        S.match(Tok::RBracket);
                    } else S.match(Tok::RBracket);
                }
                if (is_sl) {
                    bool unit_step = (stepv.is_const && stepv.imm == 1);
                    if (unit_step) { if (stv.is_const && stv.imm == INT64_MIN) stv.imm = 0; if (env.is_const && env.imm == INT64_MIN) env.imm = INT64_MAX; }
                    if (cv.type == TY_STR || cv.type == TY_STR8) cv = StrFeature::slice(E, cv, stv, env, ts, stepv);
                    else if (unit_step) cv = E.call_c3(&gsl_bridge_list_slice, cv, stv, env, TY_LIST, ts);
                    else { E.call_c1(&gsl_bridge_set_slice_step, stepv, TY_NONE); cv = E.call_c3(&gsl_bridge_list_slice_step_cur, cv, stv, env, TY_LIST, ts); }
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
        if (S.match(Tok::True))   return Val{0,true,1,-1,TY_BOOL,true};
        if (S.match(Tok::False))  return Val{0,true,0,-1,TY_BOOL,true};
        if (S.match(Tok::None))   return Val{0,true,0,-1,TY_NONE,true};
        if (S.match(Tok::Lambda)) return compile_lambda();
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
        if (S.match(Tok::LBrace)) {
            if (S.match(Tok::RBrace)) return E.call_c1(&gsl_bridge_dict_alloc, Val{0,true,0}, TY_DICT, (!tx)?ts:-1);
            size_t sc = S.cur; int bd = 1; bool has_colon = false, has_for = false;
            while (sc < S.toks.size() && bd > 0) {
                Tok st = S.toks[sc].type;
                if (st == Tok::LBrace || st == Tok::LParen || st == Tok::LBracket) ++bd;
                else if (st == Tok::RBrace || st == Tok::RParen || st == Tok::RBracket) --bd;
                else if (bd == 1 && st == Tok::Colon) has_colon = true;
                else if (bd == 1 && st == Tok::For) { has_for = true; break; }
                ++sc;
            }
            if (has_colon && has_for) return compile_dict_comp((!tx)?ts:-1);
            Val first = expr();
            if (S.match(Tok::Colon)) {
                std::vector<std::pair<Val, Val>> items; bool has_str = false; ValType vt0 = TY_INT; bool same_vt = true;
                first = DictFeature::normalize_key(E, first, &has_str);
                Val v0 = expr(); vt0 = v0.type; items.push_back({first, v0}); S.match(Tok::Comma);
                while (S.peek().type != Tok::RBrace && S.peek().type != Tok::Eof) {
                    Val k = DictFeature::normalize_key(E, expr(), &has_str); S.match(Tok::Colon);
                    Val v = expr(); if (v.type != vt0) same_vt = false;
                    items.push_back({k, v}); S.match(Tok::Comma);
                }
                S.match(Tok::RBrace);
                Val d = E.call_c1(&gsl_bridge_dict_alloc, Val{0,true,has_str?1:0}, TY_DICT, (!tx)?ts:-1);
                if (same_vt && vt0 != TY_INT) E.call_c2(&gsl_bridge_dict_set_vtype, d, Val{0,true,static_cast<int64_t>(vt0)}, TY_NONE);
                for (const auto& [k, v] : items) E.call_c3(&gsl_bridge_dict_set, d, k, v, TY_NONE);
                return d;
            }
            std::vector<Val> elems{first};
            while (S.match(Tok::Comma) && S.peek().type != Tok::RBrace && S.peek().type != Tok::Eof) elems.push_back(expr());
            S.match(Tok::RBrace);
            return SetFeature::build_from_vals(E, elems, (!tx)?ts:-1);
        }
        if (S.match(Tok::LBracket)) return ListFeature::literal_or_comp(E, (!tx)?ts:-1);
        if (S.match(Tok::Len)) {
            if (S.peek().type == Tok::LParen) return BuiltinsFeature::compile_len(E, (!tx)?ts:-1);
            return Val{0, true, reinterpret_cast<int64_t>(&gsl_bridge_len_str) | 1LL, -1, TY_FN};
        }
        if (S.match(Tok::StrCast)) {
            if (S.peek().type == Tok::LParen) { S.advance(); if (S.match(Tok::RParen)) return Val{0,true,0,-1,TY_STR8}; Val in = expr(); S.match(Tok::RParen); return StrFeature::promote(E, in); }
            return Val{0, true, TY_STR, -1, TY_INT};
        }
        if (S.match(Tok::IntCast))   { return (S.peek().type == Tok::LParen) ? BuiltinsFeature::compile_int_cast(E, (!tx)?ts:-1) : Val{0,true,TY_INT,-1,TY_INT}; }
        if (S.match(Tok::FloatCast)) { return (S.peek().type == Tok::LParen) ? BuiltinsFeature::compile_float_cast(E, ts, tx) : Val{0,true,TY_FLOAT,-1,TY_INT}; }
        if (S.match(Tok::Input))     { S.match(Tok::LParen); BuiltinsFeature::emit_prompt(E); S.match(Tok::RParen); return E.call_c0(&gsl_bridge_input_str, TY_STR, (!tx)?ts:-1); }

        if (S.peek().type == Tok::Ident) {
            std::string nm(S.advance().text);
            if (const auto* imp = S.imported_symbols.find_ptr(nm)) {
                const auto& mi = S.modules[imp->first];
                if (mi.is_native) if (auto* nl = NativeLibRegistry::find(mi.name)) {
                    Val cv;
                    if (S.peek().type != Tok::LParen && nl->get_const(imp->second, cv)) return cv;
                    if (S.peek().type != Tok::LParen && nl->emit_prop && nl->emit_prop(E, imp->second, ts, cv)) return cv;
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
                Val bout; if (BuiltinsFeature::try_call(E, nm, pa, kw, ts, tx, bout)) return bout;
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
                if (S.ctx().var_defined.count(nm)) {
                    return emit_call_fn_val(Val{E.get_var(nm), false, 0, -1, TY_FN}, pa, ts, tx);
                }
                E.warn("[Geemeth Warning] NameError: function '" + nm + "' is not defined"); return Val{0,true,0,-1,TY_INT,true};
            }
            S.last_expr_ident = nm;
            if (!S.ctx().var_defined.count(nm)) {
                if (const size_t* fp = S.func_ids.find_ptr(nm))
                    return Val{0, true, static_cast<int64_t>(S.engine_ptr ? S.engine_ptr->ensure_fn_slot(*fp) : 0), -1, TY_FN};
                if (int ci = E.find_class(nm); ci >= 0) return Val{0, true, 100 + ci, -1, TY_INT};
                if (nm == "bool")  return Val{0, true, TY_BOOL, -1, TY_INT};
                if (nm == "list" || nm == "tuple") return Val{0, true, TY_LIST, -1, TY_INT};
                if (nm == "dict")  return Val{0, true, TY_DICT, -1, TY_INT};
                if (nm == "set")   return Val{0, true, TY_SET, -1, TY_INT};
                if (nm == "object" || nm == "Exception") return Val{0, true, 0, -1, TY_INT};
                E.warn_undef(nm); return Val{0,true,0,-1,TY_INT,true};
            }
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
    CompilerExpr(std::string_view source, std::string base_dir = ".") {
        s_state_off = reinterpret_cast<const char*>(&S) - reinterpret_cast<const char*>(this);
        S.script_dir = std::move(base_dir);
        S.toks = Lexer(source, S.lex_arena).tokenize();
        S.funcs.emplace_back(); S.func_params.resize(1); func_va_idx.resize(1, -1); S.ctx_stack.push_back(FuncContext{0});
        S.cb_expr        = [](CompilerState& st, int ts, bool tx) -> Val { return from_state(st)->expr(ts, tx); };
        S.cb_cond_jump   = [](CompilerState& st, bool jt, uint32_t t) -> uint32_t { return from_state(st)->compile_cond_jump(jt, t); };
        S.cb_block       = [](CompilerState& st) { from_state(st)->compile_block(); };
        S.cb_def         = [](CompilerState& st, int oc) { from_state(st)->compile_def(oc); };
        S.cb_call_fid    = [](CompilerState& st, size_t f, const auto& p, const auto& k, int ts, bool tx, int rc, ValType rt) -> Val { return from_state(st)->emit_call_to_fid(f,p,k,ts,tx,rc,rt); };
        S.cb_promote_str = [](CompilerState& st, Val v) -> Val { return StrFeature::promote(from_state(st)->E, v); };
        S.cb_method      = [](CompilerState& st, Val o, std::string_view on, std::string_view m, int ts) -> Val { return from_state(st)->emit_method_call(o, on, m, ts); };
        S.cb_dict_to_str = &gsl_bridge_dict_to_str;
        S.cb_list_to_str = &gsl_bridge_list_to_str;
        S.cb_set_to_str  = &gsl_bridge_set_to_str;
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
        OptPass::optimize_function(S.funcs[0].lines, false);
    }
};

} // namespace Geemeth
