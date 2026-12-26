#pragma once
#include "compiler_core.hpp"

namespace Geemeth {

class CompilerStmt : public Compiler {
protected:
    static int64_t parse_exc_code(std::string_view n) noexcept {
        if (n == "ValueError") return EXC_VALUE; if (n == "KeyError") return EXC_KEY;
        if (n == "IndexError") return EXC_INDEX; if (n == "TypeError") return EXC_TYPE;
        if (n == "ZeroDivisionError") return EXC_ZERO_DIV;
        if (n == "ImportError" || n == "ModuleNotFoundError") return EXC_IMPORT;
        if (n == "AttributeError") return EXC_ATTR;
        if (n == "FileNotFoundError" || n == "OSError" || n == "IOError") return EXC_FILE;
        if (n == "AssertionError") return EXC_ASSERT;
        return EXC_EXCEPTION;
    }

    std::string parse_dotted_name() {
        std::string out(S.advance().text);
        while (S.match(Tok::Dot)) { out.push_back('.'); out.append(S.advance().text); }
        return out;
    }

    void statement() override {
        E.reset_temps(); S.skip_newlines();
        while (S.match(Tok::Semi)) S.skip_newlines();
        Tok t = S.peek().type;

        if (S.match(Tok::At)) {
            std::string dec(S.advance().text); while (S.match(Tok::Dot)) { dec.push_back('.'); dec.append(S.advance().text); }
            if (S.match(Tok::LParen)) { int d = 1; while (d > 0 && S.peek().type != Tok::Eof) { if (S.peek().type==Tok::LParen) ++d; else if (S.peek().type==Tok::RParen) --d; S.advance(); } }
            S.skip_newlines(); statement(); return;
        }
        if (t == Tok::Class) { OopFeature::compile_class(E); return; }
        if (t == Tok::Def)   { compile_def(-1); return; }

        if (S.match(Tok::Import)) {
            do {
                std::string mn = parse_dotted_name(), al = mn;
                if (S.match(Tok::As)) al = std::string(S.advance().text);
                else if (size_t dot = mn.find('.'); dot != std::string::npos && !NativeLibRegistry::find(mn)) al = mn.substr(0, dot);
                if (NativeLibRegistry::find(mn)) S.module_aliases[al] = ensure_native_mod(mn);
                else if (int mi = load_user_mod(mn); mi >= 0) S.module_aliases[al] = static_cast<size_t>(mi);
            } while (S.match(Tok::Comma));
            return;
        }
        if (S.match(Tok::From)) {
            int rdots = 0; while (S.match(Tok::Dot)) ++rdots;
            std::string mn = (S.peek().type == Tok::Ident) ? parse_dotted_name() : "";
            S.match(Tok::Import);
            int mi_i = (!rdots && NativeLibRegistry::find(mn)) ? static_cast<int>(ensure_native_mod(mn)) : load_user_mod(mn, rdots);
            S.match(Tok::LParen);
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
                if (S.peek().type == Tok::RParen) { S.advance(); break; }
                std::string_view sym = S.advance().text, al = sym; if (S.match(Tok::As)) al = S.advance().text;
                if (mi_i >= 0) {
                    const auto& mi = S.modules[mi_i];
                    if (mi.is_native) S.imported_symbols[al] = {static_cast<size_t>(mi_i), std::string(sym)};
                    else if (mi.funcs.count(sym)) S.func_ids[al] = mi.funcs.at(sym);
                    else if (mi.classes.count(sym)) S.class_aliases[al] = mi.classes.at(sym);
                    else if (mi.var_slots.count(sym)) import_mod_var(mi, sym, al);
                }
            } while (S.match(Tok::Comma));
            S.match(Tok::RParen); return;
        }

        if (S.match(Tok::Global) || S.match(Tok::Nonlocal)) {
            do { if (S.peek().type == Tok::Ident) S.ctx().global_vars.insert(S.advance().text); } while (S.match(Tok::Comma));
            return;
        }

        if (S.match(Tok::Raise)) {
            int64_t code = EXC_EXCEPTION; Val msg = StrFeature::literal(E, "");
            if (S.peek().type == Tok::Ident) {
                code = parse_exc_code(S.advance().text);
                if (S.match(Tok::LParen)) { if (S.peek().type != Tok::RParen) msg = StrFeature::promote(E, expr()); S.match(Tok::RParen); }
            }
            E.call_c2(&gsl_bridge_exc_raise, Val{0,true,code}, msg, TY_INT);
            if (S.ctx().try_depth > 0) S.ctx().try_fail_jmps.back().push_back(E.emit(OP_JMP, 0));
            return;
        }

        if (S.match(Tok::Assert)) {
            uint32_t ok_j = compile_cond_jump(true, 0);
            Val msg = S.match(Tok::Comma) ? StrFeature::promote(E, expr()) : StrFeature::literal(E, "AssertionError");
            if (S.ctx().try_depth > 0) {
                E.call_c2(&gsl_bridge_exc_raise, Val{0,true,EXC_ASSERT}, msg, TY_INT);
                S.ctx().try_fail_jmps.back().push_back(E.emit(OP_JMP, 0));
            } else E.call_v0(+[]() noexcept { emit_warning("[Geemeth Warning] AssertionError"); });
            E.patch_jmp(ok_j, static_cast<uint32_t>(S.lines().size())); return;
        }

        if (S.match(Tok::Try)) {
            S.match(Tok::Colon); E.call_v0(&gsl_bridge_exc_clear);
            ++S.ctx().try_depth; S.ctx().try_fail_jmps.emplace_back(); compile_block();
            auto fail_jmps = std::move(S.ctx().try_fail_jmps.back()); S.ctx().try_fail_jmps.pop_back(); --S.ctx().try_depth;

            Val exc_v = E.call_c0(&gsl_bridge_exc_check, TY_INT);
            uint32_t no_exc_j = E.emit(OP_TEST_JZ, E.as_hw(exc_v, 0), 0);
            uint32_t except_entry = static_cast<uint32_t>(S.lines().size());
            for (uint32_t fj : fail_jmps) E.patch_jmp(fj, except_entry);

            S.skip_newlines(); std::vector<uint32_t> end_jmps;
            while (S.match(Tok::Except)) {
                int64_t want_code = 0; std::string bind_nm;
                if (S.peek().type != Tok::Colon) {
                    if (S.peek().type == Tok::LParen) { S.advance(); while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) S.advance(); S.match(Tok::RParen); }
                    else if (S.peek().type == Tok::Ident) want_code = parse_exc_code(S.advance().text);
                    if (S.match(Tok::As) && S.peek().type == Tok::Ident) bind_nm = std::string(S.advance().text);
                }
                S.match(Tok::Colon); uint32_t skip_this = 0;
                if (want_code > EXC_EXCEPTION) {
                    Val cur_e = E.call_c0(&gsl_bridge_exc_check, TY_INT);
                    skip_this = E.emit(OP_CMP_RI_JNE, E.as_hw(cur_e, 0), static_cast<uint32_t>(want_code), 0);
                }
                if (!bind_nm.empty()) {
                    S.ctx().var_defined.insert(bind_nm); uint8_t bs = E.get_var(bind_nm);
                    S.ctx().var_types[bind_nm] = TY_STR; E.store_val(bs, StrFeature::literal(E, exc_state().msg));
                }
                E.call_v0(&gsl_bridge_exc_clear); compile_block();
                end_jmps.push_back(E.emit(OP_JMP, 0));
                if (skip_this) E.patch_jmp(skip_this, static_cast<uint32_t>(S.lines().size()));
                S.skip_newlines();
            }
            uint32_t uncaught_j = E.emit(OP_JMP, 0); // skip else if exception wasn't caught
            E.patch_jmp(no_exc_j, static_cast<uint32_t>(S.lines().size()));
            if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); S.skip_newlines(); }
            uint32_t fin_line = static_cast<uint32_t>(S.lines().size());
            E.patch_jmp(uncaught_j, fin_line);
            for (uint32_t ej : end_jmps) E.patch_jmp(ej, fin_line);
            if (S.match(Tok::Finally)) { S.match(Tok::Colon); compile_block(); }
            return;
        }

        if (S.match(Tok::With)) {
            Val ctx_v = expr(); std::string as_var;
            if (S.match(Tok::As) && S.peek().type == Tok::Ident) {
                as_var = std::string(S.advance().text); S.ctx().var_defined.insert(as_var);
                if (ctx_v.cls_idx >= 0) if (int mi = S.classes[ctx_v.cls_idx].find_method("__enter__"); mi >= 0) {
                    const auto& m = S.classes[ctx_v.cls_idx].methods[mi];
                    ctx_v = emit_call_to_fid(m.func_id, {ctx_v}, {}, -1, false, m.ret_cls, m.ret_type);
                }
                S.ctx().var_types[as_var] = ctx_v.type;
                if (ctx_v.cls_idx >= 0) S.ctx().var_cls[as_var] = ctx_v.cls_idx;
                E.store_val(E.get_var(as_var), ctx_v);
            }
            S.match(Tok::Colon); compile_block();
            if (ctx_v.type == TY_FILE) E.call_c1(&gsl_bridge_file_close, ctx_v, TY_NONE);
            else if (ctx_v.cls_idx >= 0) if (int mi = S.classes[ctx_v.cls_idx].find_method("__exit__"); mi >= 0)
                emit_call_to_fid(S.classes[ctx_v.cls_idx].methods[mi].func_id, {ctx_v, Val{0,true,0}, Val{0,true,0}, Val{0,true,0}}, {}, -1, false, -1, TY_NONE);
            return;
        }

        if (S.match(Tok::Del)) {
            if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::LBracket) {
                std::string nm(S.advance().text); S.match(Tok::LBracket); Val idx = expr(); S.match(Tok::RBracket);
                ValType vt = S.ctx().var_types.count(nm) ? S.ctx().var_types.at(nm) : TY_INT;
                Val obj{E.get_var(nm), false, 0, -1, vt};
                if (vt == TY_DICT) E.call_c2(&gsl_bridge_dict_pop, obj, DictFeature::normalize_key(E, idx), TY_INT);
                else E.call_c2(&gsl_bridge_list_pop, obj, idx, TY_INT);
            } else expr();
            return;
        }

        if (S.match(Tok::Return)) {
            if (S.peek().type == Tok::Newline || S.peek().type == Tok::Dedent || S.peek().type == Tok::Eof) {
                S.ctx().has_return = true; E.emit(OP_RET_VOID); return;
            }
            if (S.ctx().tail_acc_slot < 0 && !S.ctx().tail_fn_name.empty() &&
                S.peek().type == Tok::Ident && S.peek().text == S.ctx().tail_fn_name && S.peek(1).type == Tok::LParen) {
                size_t k = S.cur + 2; int pd = 1; bool has_kw = false;
                while (k < S.toks.size() && pd > 0) { if (S.toks[k].type==Tok::LParen) ++pd; else if (S.toks[k].type==Tok::RParen) --pd; else if (pd==1&&S.toks[k].type==Tok::Assign) has_kw=true; ++k; }
                if (!pd && !has_kw && k < S.toks.size() && (S.toks[k].type==Tok::Newline||S.toks[k].type==Tok::Dedent||S.toks[k].type==Tok::Eof)) {
                    S.advance(); S.advance(); std::vector<Val> args;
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
                        E.emit(OP_JMP, S.ctx().tail_loop_line); return;
                    }
                }
            }
            if (S.ctx().tail_acc_slot >= 0) {
                size_t j = S.cur; int pd = 0; size_t lp = 0;
                while (j < S.toks.size()) {
                    Tok jt = S.toks[j].type; if (!pd && (jt==Tok::Newline||jt==Tok::Dedent||jt==Tok::Eof)) break;
                    if (jt==Tok::LParen||jt==Tok::LBracket||jt==Tok::LBrace) ++pd; else if (jt==Tok::RParen||jt==Tok::RBracket||jt==Tok::RBrace) --pd;
                    else if (!pd && jt == Tok::Plus) lp = j; ++j;
                }
                if (lp > S.cur && lp + 3 < j && S.toks[lp+1].type == Tok::Ident && S.toks[lp+1].text == S.ctx().tail_fn_name && S.toks[lp+2].type == Tok::LParen) {
                    size_t k = lp + 3; int apd = 1; bool hc = false;
                    while (k < j && apd > 0) { if (S.toks[k].type==Tok::LParen) ++apd; else if (S.toks[k].type==Tok::RParen) --apd; else if (apd==1&&S.toks[k].type==Tok::Comma) hc=true; ++k; }
                    if (!apd && k == j && !hc) {
                        Token saved = S.toks[lp]; S.toks[lp].type = Tok::Newline; Val lhs = expr(); S.toks[lp] = saved;
                        S.advance(); S.advance(); S.advance(); Val arg = expr(); S.match(Tok::RParen);
                        uint8_t acc_s = static_cast<uint8_t>(S.ctx().tail_acc_slot);
                        uint8_t ah = E.as_hw(Val{acc_s,false,0}, 0); E.emit(OP_ADD_RR, ah, E.as_hw(lhs, 1)); E.commit_dst(acc_s, ah);
                        E.store_val(E.get_var(S.ctx().tail_param_names[0]), arg); E.emit(OP_JMP, S.ctx().tail_loop_line); return;
                    }
                }
            }
            Val r = expr();
            if (S.match(Tok::Comma)) {
                std::vector<Val> els{r}; do { els.push_back(expr()); } while (S.match(Tok::Comma));
                S.ctx().has_return = true; S.ctx().inferred_ret_type = TY_LIST;
                E.emit(OP_RET_VAL, E.as_hw(ListFeature::build_from_vals(E, els, -1, true), 0)); return;
            }
            if (!S.ctx().has_return || (r.type != TY_NONE && S.ctx().inferred_ret_type == TY_NONE)) {
                S.ctx().inferred_ret_type = r.type; S.ctx().inferred_ret_cls = r.cls_idx;
            } else if (r.type == TY_STR) S.ctx().inferred_ret_type = TY_STR;
            S.ctx().has_return = true;
            if (S.ctx().tail_acc_slot >= 0) {
                uint8_t ah = E.as_hw(Val{static_cast<uint8_t>(S.ctx().tail_acc_slot),false,0}, 1);
                if (r.is_const && !r.imm) { E.emit(OP_RET_VAL, ah); return; }
                E.emit(OP_ADD3_RR, 0, E.as_hw(r, 0), ah); E.emit(OP_RET_VAL, 0); return;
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
                S.peek(3).type == Tok::LParen && S.peek(4).type == Tok::Ident && S.peek(5).type == Tok::RParen && S.peek(6).type == Tok::Colon) {
                std::string lvar(S.peek().text), aname(S.peek(4).text);
                bool safe_arr = S.ctx().var_defined.count(aname) && S.ctx().var_types.count(aname) && S.ctx().var_types.at(aname) == TY_LIST;
                size_t be = E.find_block_end(S.cur + 7);
                bool safe_lv = S.ctx().var_defined.count(lvar) && (!S.ctx().var_types.count(lvar) || S.ctx().var_types.at(lvar) == TY_INT);
                if (safe_arr) for (size_t k = S.cur + 7; k + 1 < be; ++k) {
                    if (S.toks[k].type == Tok::Ident && S.toks[k].text == aname) {
                        Tok nt = S.toks[k+1].type; if (nt == Tok::Assign) { safe_arr = false; break; }
                        if (nt == Tok::Dot && k + 2 < be) { auto m = S.toks[k+2].text; if (m=="append"||m=="pop"||m=="clear"||m=="extend"||m=="insert"||m=="remove") { safe_arr = false; break; } }
                    }
                    if (S.toks[k].type == Tok::Ident && S.toks[k].text == lvar && (S.toks[k+1].type==Tok::MinusAssign||S.toks[k+1].type==Tok::Assign)) safe_lv = false;
                }
                if (safe_arr) {
                    S.cur += 7; uint8_t lv = E.get_var(lvar), hl = E.alloc_hidden(), lh = E.dst_hw(hl, 0);
                    E.emit(OP_LEN_ARR, lh, E.as_hw(Val{E.get_var(aname),false,0}, 1)); E.commit_dst(hl, lh);
                    uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{lv,false,0}, 0), E.as_hw(Val{hl,false,0}, 1), 0);
                    uint32_t lb = static_cast<uint32_t>(S.lines().size());
                    if (safe_lv && S.ctx().slot_u31[lv]) S.ctx().bounded_arr_var[lvar] = aname;
                    size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
                    compile_block(); S.ctx().bounded_arr_var.erase(lvar);
                    uint32_t ct = static_cast<uint32_t>(S.lines().size());
                    while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
                    E.emit(OP_CMP_JL, E.as_hw(Val{lv,false,0}, 0), E.as_hw(Val{hl,false,0}, 1), lb);
                    E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
                    S.skip_newlines(); if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); }
                    uint32_t el = static_cast<uint32_t>(S.lines().size());
                    while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
                    E.free_hidden(hl); return;
                }
            }
            size_t cp = S.cur; uint32_t eg = compile_cond_jump(false, 0); S.match(Tok::Colon); E.invalidate_u31(S.cur);
            uint32_t lb = static_cast<uint32_t>(S.lines().size());
            size_t bm = S.ctx().break_stack.size(), cm = S.ctx().continue_stack.size();
            compile_block();
            uint32_t ct = static_cast<uint32_t>(S.lines().size());
            while (S.ctx().continue_stack.size() > cm) { E.patch_jmp(S.ctx().continue_stack.back(), ct); S.ctx().continue_stack.pop_back(); }
            size_t ab = S.cur; E.reset_temps(); S.cur = cp; compile_cond_jump(true, lb); S.cur = ab;
            E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
            S.skip_newlines(); if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); }
            uint32_t el = static_cast<uint32_t>(S.lines().size());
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
                E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
                S.skip_newlines(); if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); }
                uint32_t el = static_cast<uint32_t>(S.lines().size());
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
                if (s1 && (epf || (st.is_const && sp.is_const && (sp.imm - st.imm) >= 65536))) {
                    std::vector<std::string> caps, reds; size_t be = 0;
                    if (PForFeature::analyze(E, S.cur, vn, epf, caps, reds, be)) { PForFeature::compile_worker(E, S.cur, vn, u31, st, sp, caps, reds); return; }
                }
                E.store_val(rv, st); E.invalidate_u31(S.cur, vn);
                bool mut_vn = false; size_t bei = E.find_block_end(S.cur);
                for (size_t k = S.cur; k + 1 < bei; ++k)
                    if (S.toks[k].type == Tok::Ident && S.toks[k].text == vn && S.toks[k+1].type >= Tok::Assign && S.toks[k+1].type <= Tok::ShrAssign) { mut_vn = true; break; }
                S.ctx().slot_u31[rv] = u31 && !mut_vn;
                if (s1 && !sarr.empty() && st.is_const && !st.imm && !mut_vn) S.ctx().bounded_arr_var[vn] = sarr;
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
                E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
                S.skip_newlines(); if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); }
                uint32_t el = static_cast<uint32_t>(S.lines().size());
                while (S.ctx().break_stack.size() > bm) { E.patch_jmp(S.ctx().break_stack.back(), el); S.ctx().break_stack.pop_back(); }
                return;
            }
            Val iv = expr(); std::string iname = S.last_expr_ident; S.match(Tok::Colon);
            ValType ety = TY_INT; int ecls = -1;
            if (iv.type == TY_DICT || iv.type == TY_SET) { iv = E.call_c1(&gsl_bridge_dict_keys, iv, TY_LIST); if (!iname.empty()) if (auto* p = S.ctx().dict_key_types.find_ptr(iname)) ety = *p; }
            else if (iv.type == TY_STR)  { iv = E.call_c1(&gsl_bridge_str_chars, iv, TY_LIST); ety = TY_STR8; }
            else if (iv.type == TY_STR8) { iv = E.call_c1(&gsl_bridge_str8_chars, iv, TY_LIST); ety = TY_STR8; }
            else if (iv.type == TY_FILE) { iv = E.call_c1(&gsl_bridge_file_readlines, iv, TY_LIST); ety = TY_STR; }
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
            E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
            S.skip_newlines(); if (S.match(Tok::Else)) { S.match(Tok::Colon); compile_block(); }
            uint32_t el = static_cast<uint32_t>(S.lines().size());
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
                else if (tt.text == "dict") at = TY_DICT; else if (tt.text == "list") at = TY_LIST;
                else if (tt.text == "set") at = TY_SET; else if (tt.text == "bool") at = TY_BOOL;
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
                if (S.ctx().unrolled_dicts.count(nm) && S.peek(2).type != Tok::LBracket) {
                    // Check single bracket unrolled dict access
                    size_t save_c = S.cur; S.match(Tok::LBracket); std::string kid; Val kv;
                    if (DictFeature::parse_const_key(S.toks, S.cur, kid, kv) && S.match(Tok::RBracket) && S.peek().type != Tok::LBracket) {
                        auto& ud = S.ctx().unrolled_dicts[nm]; auto& ent = ud.entries[kid];
                        if (S.match(Tok::Assign)) {
                            Val rhs = expr();
                            if (rhs.type == TY_FLOAT) { if (!ent.is_xmm) { auto [xs, xr] = E.get_xmm_var("__ud_" + nm + "_" + kid); ent.slot = xs; ent.is_xmm = xr; } E.store_xmm(ent.slot, ent.is_xmm, rhs); }
                            else { if (!ent.slot && !ent.present) ent.slot = IrEmitter::alloc_slot_from(S.ctx()); ent.is_xmm = false; E.store_val(ent.slot, rhs); S.ctx().slot_u31[ent.slot] = rhs.u31; }
                            ent.type = rhs.type; if (!ent.present) { ent.present = true; ++ud.const_len; }
                            return;
                        } else if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) {
                            bool sub = S.toks[S.cur - 1].type == Tok::MinusAssign; Val rhs = expr();
                            if (ent.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                                uint8_t rx = E.as_xmm(rhs, 1);
                                if (ent.is_xmm) E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, ent.slot, rx);
                                else { E.emit(OP_XLOAD_MEM, 0, ent.slot); E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx); E.emit(OP_XSTORE_MEM, ent.slot, 0); }
                                ent.type = TY_FLOAT;
                            } else { uint8_t dh = E.as_hw(Val{ent.slot,false,0}, 0); E.emit(sub ? OP_SUB_RR : OP_ADD_RR, dh, E.as_hw(rhs, 1)); E.commit_dst(ent.slot, dh); S.ctx().slot_u31[ent.slot] = false; }
                            return;
                        }
                    }
                    S.cur = save_c;
                }
                uint8_t as = E.get_var(nm);
                ValType vty = S.ctx().var_types.count(nm) ? S.ctx().var_types.at(nm) : TY_INT;
                int vcls = S.ctx().var_cls.count(nm) ? S.ctx().var_cls.at(nm) : -1;
                std::vector<Val> idxs;
                while (S.match(Tok::LBracket)) { idxs.push_back(expr()); S.match(Tok::RBracket); }
                Val target{as, false, 0, vcls, vty}; std::string cur_nm = nm; ValType cur_ty = vty;
                for (size_t k = 0; k + 1 < idxs.size(); ++k) {
                    if (cur_ty == TY_DICT) target = E.call_c2(&gsl_bridge_dict_get, target, DictFeature::normalize_key(E, idxs[k]), TY_INT);
                    else                   target = ListFeature::get_item(E, target, cur_nm, idxs[k]);
                    cur_nm.clear();
                    // Inner containers from list[list] or dict[dict] default to list unless dict
                    if (cur_ty == TY_LIST) target.type = TY_LIST;
                    cur_ty = target.type;
                }
                Val idx = idxs.back();
                if (target.cls_idx >= 0 && idxs.size() == 1) if (int mi = S.classes[target.cls_idx].find_method("__setitem__"); mi >= 0 && S.match(Tok::Assign)) {
                    emit_call_to_fid(S.classes[target.cls_idx].methods[mi].func_id, {target, idx, expr()}, {}, -1, false, -1, TY_NONE); return;
                }
                if (cur_ty == TY_DICT) {
                    idx = DictFeature::normalize_key(E, idx);
                    if (S.match(Tok::Assign)) {
                        Val rhs = expr();
                        if (!cur_nm.empty()) { S.ctx().dict_val_types[cur_nm] = rhs.type; S.ctx().dict_key_types[cur_nm] = idx.type; }
                        E.call_c2(&gsl_bridge_dict_set_vtype, target, Val{0,true,static_cast<int64_t>(rhs.type)}, TY_NONE);
                        E.call_c3(&gsl_bridge_dict_set, target, idx, rhs, TY_NONE);
                    } else if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) {
                        bool sub = S.toks[S.cur - 1].type == Tok::MinusAssign; Val rhs = expr();
                        ValType dvt = (!cur_nm.empty() && S.ctx().dict_val_types.count(cur_nm)) ? S.ctx().dict_val_types.at(cur_nm) : TY_INT;
                        Val cur = E.call_c2(&gsl_bridge_dict_get, target, idx, dvt);
                        if (dvt == TY_FLOAT || rhs.type == TY_FLOAT) {
                            if (!cur_nm.empty()) S.ctx().dict_val_types[cur_nm] = TY_FLOAT;
                            uint8_t xt = E.alloc_xtemp(); E.emit(OP_GP2X, xt, E.as_hw(cur, 0));
                            E.emit(sub ? OP_XSUB_RR : OP_XADD_RR, xt, E.as_xmm(rhs, 1));
                            E.call_c3(&gsl_bridge_dict_set, target, idx, Val{xt,false,0,-1,TY_FLOAT,false,true}, TY_NONE);
                        } else {
                            uint8_t dh = E.as_hw(cur, 0); E.emit(sub ? OP_SUB_RR : OP_ADD_RR, dh, E.as_hw(rhs, 1)); E.commit_dst(cur.slot, dh);
                            E.call_c3(&gsl_bridge_dict_set, target, idx, cur, TY_NONE);
                        }
                    }
                    return;
                }
                uint8_t tgt_slot = target.slot;
                if (idxs.size() > 1 && target.is_const) { tgt_slot = E.alloc_hidden(); E.store_val(tgt_slot, target); }
                if (S.match(Tok::Assign)) ListFeature::set_item(E, tgt_slot, cur_nm, idx, expr());
                else if (S.match(Tok::PlusAssign) || S.match(Tok::MinusAssign)) ListFeature::set_item(E, tgt_slot, cur_nm, idx, expr(), true, S.toks[S.cur-1].type==Tok::MinusAssign);
                if (idxs.size() > 1 && target.is_const) E.free_hidden(tgt_slot);
                return;
            }
            if (S.peek(1).type == Tok::Dot) {
                std::string on(S.advance().text); if (S.module_aliases.count(on)) { expr(); return; }
                if (int ci = E.find_class(on); !S.ctx().var_defined.count(on) && ci >= 0) {
                    S.advance(); std::string mem(S.advance().text);
                    if (S.match(Tok::Assign)) {
                        Val rhs = expr();
                        if (!rhs.is_const) { uint8_t hs = E.alloc_hidden(); E.store_val(hs, rhs); rhs = Val{hs, false, 0, rhs.cls_idx, rhs.type, rhs.u31, rhs.is_xmm}; }
                        S.classes[ci].class_attrs[mem] = rhs;
                    }
                    return;
                }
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
                if (aug == Tok::FloorDivAssign || aug == Tok::ModAssign) { E.call_c2(aug==Tok::FloorDivAssign?&gsl_bridge_py_floordiv:&gsl_bridge_py_mod, Val{d,false,0}, rhs, TY_INT, d); return; }
                if (aug == Tok::PowAssign) { E.call_c2(&gsl_bridge_ipow, Val{d,false,0}, rhs, TY_INT, d); return; }
                uint8_t dh = E.as_hw(Val{d,false,0}, 0);
                #define AUG_OP(tk, rr, ri) else if (aug == Tok::tk) { if (rhs.is_const&&rhs.imm>=INT32_MIN&&rhs.imm<=INT32_MAX) E.emit(ri,dh,static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); else E.emit(rr,dh,E.as_hw(rhs,1)); }
                if (aug == Tok::MulAssign) { if (rhs.is_const&&rhs.imm>=INT32_MIN&&rhs.imm<=INT32_MAX) E.emit(OP_MUL_RI32,dh,dh,static_cast<uint32_t>(static_cast<int32_t>(rhs.imm))); else E.emit(OP_MUL_RR,dh,E.as_hw(rhs,1)); }
                AUG_OP(AndAssign, OP_AND_RR, OP_AND_RI32) AUG_OP(OrAssign, OP_OR_RR, OP_OR_RI32) AUG_OP(XorAssign, OP_XOR_RR, OP_XOR_RI32)
                else if (aug == Tok::ShlAssign) { if (rhs.is_const&&rhs.imm>=0&&rhs.imm<64) E.emit(OP_SHL_RI8,dh,static_cast<uint8_t>(rhs.imm)); else E.emit(OP_SHL_RR,dh,E.as_hw(rhs,1)); }
                else if (aug == Tok::ShrAssign) { if (rhs.is_const&&rhs.imm>=0&&rhs.imm<64) E.emit(OP_SAR_RI8,dh,static_cast<uint8_t>(rhs.imm)); else E.emit(OP_SAR_RR,dh,E.as_hw(rhs,1)); }
                #undef AUG_OP
                E.commit_dst(d, dh); return;
            }
            if (S.peek(1).type == Tok::LParen) { expr(); return; }
        }
        S.advance();
    }
};

} // namespace Geemeth
