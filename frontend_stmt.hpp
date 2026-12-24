#pragma once
#include "frontend_compiler.hpp"

namespace Geemeth {

inline bool Compiler::analyze_for_parallel(size_t body_pos, const std::string& loop_var, bool explicit_pfor,
                                           std::vector<std::string>& captures, std::vector<std::string>& reductions,
                                           size_t& body_end_out) const {
    body_end_out = find_block_end(body_pos);
    if (ctx_stack.back().in_pfor_worker) return false;

    std::unordered_map<std::string, bool> is_red;
    std::unordered_map<std::string, bool> is_read;
    std::unordered_map<std::string, bool> is_local;
    std::vector<std::string> ordered_vars;

    int depth = 0;
    size_t i = body_pos;
    while (i < body_end_out && toks[i].type == Tok::Newline) ++i;
    bool has_indent = (i < body_end_out && toks[i].type == Tok::Indent);
    if (has_indent) ++i;

    for (; i < body_end_out; ++i) {
        const Token& tk = toks[i];
        if (tk.type == Tok::Indent) { ++depth; continue; }
        if (tk.type == Tok::Dedent) { if (depth > 0) --depth; continue; }
        if (tk.type == Tok::Return || tk.type == Tok::Def || tk.type == Tok::Class) return false;
        if (!explicit_pfor && (tk.type == Tok::Print || tk.type == Tok::Input)) return false;
        if ((tk.type == Tok::Break || tk.type == Tok::Continue) && depth == 0) return false;

        if (tk.type == Tok::Ident) {
            if (i > 0 && toks[i - 1].type == Tok::Dot) continue;

            if (i + 1 < body_end_out && toks[i + 1].type == Tok::LParen) {
                if (!explicit_pfor) {
                    if (tk.text != "sqrt" && tk.text != "pow") return false;
                }
                continue;
            }
            if (i + 1 < body_end_out && toks[i + 1].type == Tok::Dot) {
                if (!explicit_pfor) return false;
                if (ctx_stack.back().var_defined.count(tk.text) && !is_read.count(tk.text)) {
                    is_read[tk.text] = true;
                    ordered_vars.push_back(tk.text);
                }
                continue;
            }
            if (i + 1 < body_end_out && toks[i + 1].type == Tok::LBracket) {
                if (ctx_stack.back().var_types.count(tk.text) && ctx_stack.back().var_types.at(tk.text) == TY_DICT) {
                    return false;
                }
                if (!explicit_pfor) {
                    size_t j = i + 2;
                    int bd = 1;
                    while (j < body_end_out && bd > 0) {
                        if (toks[j].type == Tok::LBracket) ++bd;
                        else if (toks[j].type == Tok::RBracket) --bd;
                        ++j;
                    }
                    if (j < body_end_out && (toks[j].type == Tok::Assign || toks[j].type == Tok::PlusAssign || toks[j].type == Tok::MinusAssign)) {
                        if (!(i + 3 < body_end_out && toks[i + 2].type == Tok::Ident && toks[i + 2].text == loop_var && toks[i + 3].type == Tok::RBracket)) {
                            return false;
                        }
                    }
                }
                if (ctx_stack.back().var_defined.count(tk.text) && !is_read.count(tk.text)) {
                    is_read[tk.text] = true;
                    ordered_vars.push_back(tk.text);
                }
                continue;
            }

            if (tk.text == loop_var) continue;

            Tok nt = (i + 1 < body_end_out) ? toks[i + 1].type : Tok::Eof;
            bool outer_exists = ctx_stack.back().var_defined.count(tk.text) > 0;
            if (outer_exists) {
                if (!is_read.count(tk.text) && !is_red.count(tk.text)) ordered_vars.push_back(tk.text);
                if (nt == Tok::PlusAssign || nt == Tok::MinusAssign) {
                    is_red[tk.text] = true;
                } else if (nt == Tok::Assign) {
                    return false;
                } else {
                    is_read[tk.text] = true;
                }
            } else {
                is_local[tk.text] = true;
            }
        }
    }

    for (const auto& v : ordered_vars) {
        if (is_red[v] && is_read[v]) return false;
        if (is_red[v]) reductions.push_back(v);
        else captures.push_back(v);
    }

    if (captures.size() + reductions.size() > 28) return false;

    if (!explicit_pfor && !is_local.empty()) {
        int bd = 0;
        for (size_t k = body_end_out; k < toks.size(); ++k) {
            if (toks[k].type == Tok::Eof) break;
            if (toks[k].type == Tok::Indent) ++bd;
            else if (toks[k].type == Tok::Dedent) {
                if (bd == 0) break;
                --bd;
            } else if (toks[k].type == Tok::Ident && is_local.count(toks[k].text)) {
                return false;
            }
        }
    }

    return true;
}

inline void Compiler::compile_pfor_worker(size_t body_pos, const std::string& loop_var, bool loop_u31,
                                          Val start_val, Val stop_val,
                                          const std::vector<std::string>& captures,
                                          const std::vector<std::string>& reductions) {
    size_t worker_fid = funcs.size();
    funcs.emplace_back();
    uint64_t worker_fn_slot = engine_ptr ? engine_ptr->ensure_fn_slot(worker_fid) : 0;

    static constexpr uint8_t PFOR_DESC_BASE = 192;
    auto store_desc_val = [&](uint8_t off, Val v) {
        uint8_t vh = as_hw(v, 0);
        emit(OP_STORE_MEM, static_cast<uint64_t>(PFOR_DESC_BASE + off), vh);
    };
    store_desc_val(0, start_val);
    store_desc_val(1, stop_val);
    emit_load_imm_hw(0, static_cast<int64_t>(worker_fn_slot));
    emit(OP_STORE_MEM, PFOR_DESC_BASE + 2, 0);
    store_desc_val(3, Val{0, true, static_cast<int64_t>(captures.size())});
    store_desc_val(4, Val{0, true, static_cast<int64_t>(reductions.size())});

    uint64_t red_float_mask = 0;
    for (size_t r = 0; r < reductions.size(); ++r) {
        auto it = ctx().var_types.find(reductions[r]);
        if (it != ctx().var_types.end() && it->second == TY_FLOAT) red_float_mask |= (1ULL << r);
    }
    emit_load_imm_hw(0, static_cast<int64_t>(red_float_mask));
    emit(OP_STORE_MEM, PFOR_DESC_BASE + 5, 0);

    for (size_t c = 0; c < captures.size(); ++c) {
        const std::string& cname = captures[c];
        bool is_flt = ctx().var_types.count(cname) && ctx().var_types[cname] == TY_FLOAT;
        if (is_flt) {
            auto [xs, is_xr] = get_xmm_var(cname);
            if (is_xr) emit(OP_XSTORE_MEM, static_cast<uint64_t>(PFOR_DESC_BASE + 6 + c), xs);
            else { emit(OP_XLOAD_MEM, 0, xs); emit(OP_XSTORE_MEM, static_cast<uint64_t>(PFOR_DESC_BASE + 6 + c), 0); }
        } else {
            uint8_t cs = ctx().var_slots[cname];
            uint8_t ch = as_hw(Val{cs, false, 0}, 0);
            emit(OP_STORE_MEM, static_cast<uint64_t>(PFOR_DESC_BASE + 6 + c), ch);
        }
    }

    if (engine_ptr) {
        uint8_t dreg = alloc_temp();
        uint8_t dh = dst_hw(dreg, 0);
        emit(OP_LEA_FRAME, dh, PFOR_DESC_BASE);
        commit_dst(dreg, dh);
        uint8_t arg_h = as_hw(Val{dreg, false, 0}, 1);
        emit(OP_CALL_I64_1, dh, arg_h, reinterpret_cast<uint64_t>(&gsl_bridge_pfor));
    }

    for (size_t r = 0; r < reductions.size(); ++r) {
        const std::string& rname = reductions[r];
        uint64_t desc_off = static_cast<uint64_t>(PFOR_DESC_BASE + 6 + captures.size() + r);
        bool is_flt = ((red_float_mask >> r) & 1ULL) != 0;
        if (is_flt) {
            auto [xs, is_xr] = get_xmm_var(rname);
            emit(OP_XLOAD_MEM, 0, desc_off);
            if (is_xr) emit(OP_XADD_RR, xs, 0);
            else { emit(OP_XLOAD_MEM, 1, xs); emit(OP_XADD_RR, 1, 0); emit(OP_XSTORE_MEM, xs, 1); }
        } else {
            uint8_t rslot = ctx().var_slots[rname];
            ctx().slot_u31[rslot] = false;
            uint8_t tmp = alloc_temp();
            uint8_t th = dst_hw(tmp, 1);
            emit(OP_LOAD_MEM, th, desc_off);
            commit_dst(tmp, th);
            uint8_t rh_in = as_hw(Val{tmp, false, 0}, 1);
            uint8_t dh = as_hw(Val{rslot, false, 0}, 0);
            emit(OP_ADD_RR, dh, rh_in);
            commit_dst(rslot, dh);
        }
    }

    FuncContext wctx;
    wctx.fn_id = worker_fid;
    wctx.in_pfor_worker = true;
    wctx.min_spill_slot = std::max<uint8_t>(7, static_cast<uint8_t>(2 + captures.size() + reductions.size()));

    pre_allocate_hot_vars(wctx, body_pos, false);

    if (!wctx.var_slots.count(loop_var)) wctx.var_slots[loop_var] = alloc_slot_from(wctx);
    uint8_t w_loop = wctx.var_slots[loop_var];
    uint8_t w_stop = alloc_slot_from(wctx);
    wctx.var_defined.insert(loop_var);
    for (const auto& c : captures) {
        if (!wctx.var_slots.count(c)) wctx.var_slots[c] = alloc_slot_from(wctx);
        wctx.var_defined.insert(c);
    }
    for (const auto& r : reductions) {
        if (!wctx.var_slots.count(r)) wctx.var_slots[r] = alloc_slot_from(wctx);
        wctx.var_defined.insert(r);
    }

    for (const auto& c : captures) {
        if (ctx().var_types.count(c)) wctx.var_types[c] = ctx().var_types[c];
        if (ctx().var_cls.count(c))   wctx.var_cls[c]   = ctx().var_cls[c];
        if (ctx().var_slots.count(c)) {
            uint8_t cs = ctx().var_slots[c];
            wctx.slot_u31[wctx.var_slots[c]] = ctx().slot_u31[cs];
        }
    }
    for (const auto& r : reductions) {
        if (ctx().var_types.count(r)) wctx.var_types[r] = ctx().var_types[r];
    }
    wctx.var_types[loop_var] = TY_INT;
    wctx.slot_u31[w_loop] = loop_u31;
    wctx.slot_u31[w_stop] = loop_u31;

    size_t saved_cur = cur;
    ctx_stack.push_back(std::move(wctx));

    auto load_wctx_input = [&](uint8_t dst_slot, uint64_t off) {
        if (is_hw_slot(dst_slot)) {
            emit(OP_LOAD_MEM, slot_to_hw(dst_slot), off);
        } else {
            emit(OP_LOAD_MEM, 0, off);
            emit(OP_STORE_MEM, dst_slot, 0);
        }
    };
    load_wctx_input(w_loop, 0);
    load_wctx_input(w_stop, 1);
    for (size_t c = 0; c < captures.size(); ++c) {
        const std::string& cname = captures[c];
        if (ctx().var_types.count(cname) && ctx().var_types[cname] == TY_FLOAT) {
            auto [xs, is_xr] = get_xmm_var(cname);
            if (is_xr) emit(OP_XLOAD_MEM, xs, static_cast<uint64_t>(2 + c));
            else { emit(OP_XLOAD_MEM, 0, static_cast<uint64_t>(2 + c)); emit(OP_XSTORE_MEM, xs, 0); }
        } else {
            load_wctx_input(ctx().var_slots[cname], static_cast<uint64_t>(2 + c));
        }
    }
    for (size_t r = 0; r < reductions.size(); ++r) {
        const std::string& rname = reductions[r];
        if (ctx().var_types.count(rname) && ctx().var_types[rname] == TY_FLOAT) {
            auto [xs, is_xr] = get_xmm_var(rname);
            store_xmm_val(xs, is_xr, Val{0, true, 0, -1, TY_FLOAT});
        } else {
            store_val_to_slot(ctx().var_slots[rname], Val{0, true, 0});
        }
    }

    uint8_t lh_g = as_hw(Val{w_loop, false, 0}, 0);
    uint8_t sh_g = as_hw(Val{w_stop, false, 0}, 1);
    uint32_t entry_guard = emit(OP_CMP_JGE, lh_g, sh_g, 0);

    uint32_t loop_body = static_cast<uint32_t>(lines().size());
    size_t break_mark = ctx().break_stack.size();
    size_t cont_mark  = ctx().continue_stack.size();

    cur = body_pos;
    compile_block();

    uint32_t cont_target = static_cast<uint32_t>(lines().size());
    while (ctx().continue_stack.size() > cont_mark) {
        patch_jump_target(ctx().continue_stack.back(), cont_target);
        ctx().continue_stack.pop_back();
    }

    if (is_hw_slot(w_loop)) emit(OP_ADD_RI8, slot_to_hw(w_loop), 1);
    else emit(OP_ADD_MEM_I8, w_loop, 1);

    uint8_t lh_b = as_hw(Val{w_loop, false, 0}, 0);
    uint8_t sh_b = as_hw(Val{w_stop, false, 0}, 1);
    emit(OP_CMP_JL, lh_b, sh_b, loop_body);

    uint32_t exit_line = static_cast<uint32_t>(lines().size());
    patch_jump_target(entry_guard, exit_line);
    while (ctx().break_stack.size() > break_mark) {
        patch_jump_target(ctx().break_stack.back(), exit_line);
        ctx().break_stack.pop_back();
    }

    for (size_t r = 0; r < reductions.size(); ++r) {
        const std::string& rname = reductions[r];
        uint64_t out_off = static_cast<uint64_t>(2 + captures.size() + r);
        if (ctx().var_types.count(rname) && ctx().var_types[rname] == TY_FLOAT) {
            auto [xs, is_xr] = get_xmm_var(rname);
            if (is_xr) emit(OP_XSTORE_MEM, out_off, xs);
            else { emit(OP_XLOAD_MEM, 0, xs); emit(OP_XSTORE_MEM, out_off, 0); }
        } else {
            uint8_t rh = as_hw(Val{ctx().var_slots[rname], false, 0}, 0);
            emit(OP_STORE_MEM, out_off, rh);
        }
    }
    emit(OP_RET_VOID);

    size_t after_body = cur;
    ctx_stack.pop_back();
    cur = (after_body > saved_cur) ? after_body : saved_cur;
}

inline void Compiler::statement() {
    reset_temps();
    skip_newlines();
    Tok t = peek().type;

    if (t == Tok::Class) { compile_class(); return; }
    if (t == Tok::Def)   { compile_def(-1); return; }

    if (match(Tok::Import)) {
        do {
            std::string mname = advance().text;
            std::string alias = mname;
            if (match(Tok::As)) alias = advance().text;
            if (mname == "math" || mname == "time" || mname == "random" || mname == "sys") {
                module_aliases[alias] = ensure_native_module(mname);
            } else {
                int mi = load_user_module(mname);
                if (mi >= 0) module_aliases[alias] = static_cast<size_t>(mi);
            }
        } while (match(Tok::Comma));
        return;
    }

    if (match(Tok::From)) {
        std::string mname = advance().text;
        match(Tok::Import);
        int mi_idx = -1;
        if (mname == "math" || mname == "time" || mname == "random" || mname == "sys") {
            mi_idx = static_cast<int>(ensure_native_module(mname));
        } else {
            mi_idx = load_user_module(mname);
        }
        if (match(Tok::Star)) {
            if (mi_idx >= 0) {
                const auto& mi = modules[mi_idx];
                if (mi.is_native) {
                    if (mname == "math") {
                        for (const char* s : {"sqrt","sin","cos","tan","asin","acos","atan","atan2","log","log10","exp","pow","floor","ceil","fabs","pi","e","tau"})
                            imported_symbols[s] = {static_cast<size_t>(mi_idx), s};
                    } else if (mname == "time") {
                        for (const char* s : {"time","perf_counter","sleep"})
                            imported_symbols[s] = {static_cast<size_t>(mi_idx), s};
                    } else if (mname == "random") {
                        for (const char* s : {"random","randint","seed"})
                            imported_symbols[s] = {static_cast<size_t>(mi_idx), s};
                    } else if (mname == "sys") {
                        imported_symbols["exit"] = {static_cast<size_t>(mi_idx), "exit"};
                    }
                } else {
                    for (const auto& [fn, fid] : mi.funcs) {
                        func_ids[fn] = fid;
                    }
                    for (const auto& [cn, ci] : mi.classes) {
                        class_aliases[cn] = ci;
                    }
                    for (const auto& [vn, vslot] : mi.var_slots) {
                        if (vn == "__name__") continue;
                        uint8_t ds = get_var(vn);
                        ctx().var_defined.insert(vn);
                        ValType vt = mi.var_types.count(vn) ? mi.var_types.at(vn) : TY_INT;
                        ctx().var_types[vn] = vt;
                        if (mi.var_cls.count(vn)) ctx().var_cls[vn] = mi.var_cls.at(vn);
                        uint8_t ph = as_hw(Val{0, true, reinterpret_cast<int64_t>(mi.mod_ctx)}, 1);
                        if (vt == TY_FLOAT) {
                            auto [xs, is_xr] = get_xmm_var(vn);
                            uint8_t dh = dst_hw(alloc_temp(), 0);
                            emit(OP_LOAD_PTR_OFF, dh, ph, vslot);
                            emit(OP_GP2X, is_xr ? xs : 0, dh);
                            if (!is_xr) emit(OP_XSTORE_MEM, xs, 0);
                        } else {
                            uint8_t dh = dst_hw(ds, 0);
                            emit(OP_LOAD_PTR_OFF, dh, ph, vslot);
                            commit_dst(ds, dh);
                        }
                    }
                }
            }
            return;
        }
        do {
            std::string sym = advance().text;
            std::string alias = sym;
            if (match(Tok::As)) alias = advance().text;
            if (mi_idx >= 0) {
                const auto& mi = modules[mi_idx];
                if (mi.is_native) {
                    imported_symbols[alias] = {static_cast<size_t>(mi_idx), sym};
                } else {
                    if (mi.funcs.count(sym)) func_ids[alias] = mi.funcs.at(sym);
                    else if (mi.classes.count(sym)) class_aliases[alias] = mi.classes.at(sym);
                    else if (mi.var_slots.count(sym)) {
                        uint8_t vslot = mi.var_slots.at(sym);
                        uint8_t ds = get_var(alias);
                        ctx().var_defined.insert(alias);
                        ValType vt = mi.var_types.count(sym) ? mi.var_types.at(sym) : TY_INT;
                        ctx().var_types[alias] = vt;
                        if (mi.var_cls.count(sym)) ctx().var_cls[alias] = mi.var_cls.at(sym);
                        uint8_t ph = as_hw(Val{0, true, reinterpret_cast<int64_t>(mi.mod_ctx)}, 1);
                        if (vt == TY_FLOAT) {
                            auto [xs, is_xr] = get_xmm_var(alias);
                            uint8_t dh = dst_hw(alloc_temp(), 0);
                            emit(OP_LOAD_PTR_OFF, dh, ph, vslot);
                            emit(OP_GP2X, is_xr ? xs : 0, dh);
                            if (!is_xr) emit(OP_XSTORE_MEM, xs, 0);
                        } else {
                            uint8_t dh = dst_hw(ds, 0);
                            emit(OP_LOAD_PTR_OFF, dh, ph, vslot);
                            commit_dst(ds, dh);
                        }
                    }
                }
            }
        } while (match(Tok::Comma));
        return;
    }

    if (match(Tok::Return)) {
        if (peek().type == Tok::Newline || peek().type == Tok::Dedent || peek().type == Tok::Eof) {
            emit(OP_RET_VOID);
        } else {
            Val r = expr();
            if (match(Tok::Comma)) {
                std::vector<Val> elems{r};
                do { elems.push_back(expr()); } while (match(Tok::Comma));
                uint8_t dst = alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t ch = as_hw(Val{0, true, static_cast<int64_t>(elems.size())}, 1);
                uint8_t zh = as_hw(Val{0, true, 0}, 2);
                emit(OP_CALL_I64_2, dh, ch, zh, reinterpret_cast<uint64_t>(&gsl_bridge_alloc_list));
                commit_dst(dst, dh);
                for (size_t i = 0; i < elems.size(); ++i) {
                    uint8_t ah = as_hw(Val{dst, false, 0}, 0);
                    uint8_t ih = as_hw(Val{0, true, static_cast<int64_t>(i)}, 1);
                    uint8_t vh = as_hw(elems[i], 2);
                    emit(OP_ARR_SET, ah, ih, vh);
                }
                uint8_t rh = as_hw(Val{dst, false, 0}, 0);
                emit(OP_RET_VAL, rh);
                return;
            }
            if (r.type == TY_FLOAT) {
                uint8_t xr = as_xmm(r, 0);
                emit(OP_XRET_VAL, xr);
            } else {
                uint8_t rh = as_hw(r, 0);
                emit(OP_RET_VAL, rh);
            }
        }
        return;
    }

    if (match(Tok::Pass)) return;

    if (match(Tok::While)) {
        size_t cond_tok_pos = cur;
        uint32_t entry_guard = compile_cond_jump(false, 0);
        match(Tok::Colon);

        invalidate_u31_in_block(cur);

        uint32_t loop_body = static_cast<uint32_t>(lines().size());
        size_t break_mark = ctx().break_stack.size();
        size_t cont_mark  = ctx().continue_stack.size();
        compile_block();

        uint32_t cont_target = static_cast<uint32_t>(lines().size());
        while (ctx().continue_stack.size() > cont_mark) {
            patch_jump_target(ctx().continue_stack.back(), cont_target);
            ctx().continue_stack.pop_back();
        }

        size_t after_body_pos = cur;
        reset_temps();
        cur = cond_tok_pos;
        compile_cond_jump(true, loop_body);
        cur = after_body_pos;

        uint32_t exit_line = static_cast<uint32_t>(lines().size());
        patch_jump_target(entry_guard, exit_line);

        while (ctx().break_stack.size() > break_mark) {
            patch_jump_target(ctx().break_stack.back(), exit_line);
            ctx().break_stack.pop_back();
        }
        return;
    }

    if (t == Tok::For || t == Tok::PFor) {
        bool explicit_pfor = (advance().type == Tok::PFor);
        std::string var_name = advance().text;

        // Check `for idx, val in enumerate(seq):`
        if (match(Tok::Comma)) {
            std::string val_name = advance().text;
            uint8_t r_idx = get_var(var_name);
            uint8_t r_val = get_var(val_name);
            ctx().var_defined.insert(var_name);
            ctx().var_defined.insert(val_name);
            ctx().var_types[var_name] = TY_INT;
            match(Tok::In);
            if (peek().type == Tok::Ident && peek().text == "enumerate") {
                advance();
                match(Tok::LParen);
            }
            Val iter_v = expr();
            std::string iter_name = last_expr_ident;
            if (toks[cur].type == Tok::RParen) advance();
            match(Tok::Colon);

            ValType elem_ty = TY_INT;
            int elem_cls = -1;
            if (iter_v.type == TY_STR) {
                uint8_t tmp = alloc_temp(); uint8_t dh = dst_hw(tmp, 0);
                uint8_t ah = as_hw(iter_v, 1);
                emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_str_chars));
                commit_dst(tmp, dh); iter_v = Val{tmp, false, 0, -1, TY_LIST}; elem_ty = TY_STR8;
            } else if (iter_v.type == TY_STR8) {
                uint8_t tmp = alloc_temp(); uint8_t dh = dst_hw(tmp, 0);
                uint8_t ah = as_hw(iter_v, 1);
                emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_str8_chars));
                commit_dst(tmp, dh); iter_v = Val{tmp, false, 0, -1, TY_LIST}; elem_ty = TY_STR8;
            } else if (!iter_name.empty()) {
                if (ctx().list_elem_types.count(iter_name)) elem_ty = ctx().list_elem_types[iter_name];
                if (ctx().list_elem_cls.count(iter_name))   elem_cls = ctx().list_elem_cls[iter_name];
            }
            ctx().var_types[val_name] = elem_ty;
            if (elem_cls >= 0) ctx().var_cls[val_name] = elem_cls;

            uint8_t arr_slot = alloc_hidden_slot();
            uint8_t len_slot = alloc_hidden_slot();
            store_val_to_slot(arr_slot, iter_v);
            store_val_to_slot(r_idx, Val{0, true, 0});
            uint8_t ah_len = as_hw(Val{arr_slot, false, 0}, 1);
            uint8_t lh_len = dst_hw(len_slot, 0);
            emit(OP_LEN_ARR, lh_len, ah_len);
            commit_dst(len_slot, lh_len);

            uint8_t ih_cmp = as_hw(Val{r_idx, false, 0}, 0);
            uint8_t lh_cmp = as_hw(Val{len_slot, false, 0}, 1);
            uint32_t entry_guard = emit(OP_CMP_JGE, ih_cmp, lh_cmp, 0);

            uint32_t loop_body = static_cast<uint32_t>(lines().size());
            uint8_t ah_get = as_hw(Val{arr_slot, false, 0}, 0);
            uint8_t ih_get = as_hw(Val{r_idx, false, 0}, 1);
            uint8_t vh_get = dst_hw(r_val, 0);
            emit(OP_ARR_GET, vh_get, ah_get, ih_get);
            if (elem_ty == TY_FLOAT) {
                auto [xs, is_xr] = get_xmm_var(val_name);
                emit(OP_GP2X, is_xr ? xs : 0, vh_get);
                if (!is_xr) emit(OP_XSTORE_MEM, xs, 0);
            } else {
                commit_dst(r_val, vh_get);
            }

            size_t break_mark = ctx().break_stack.size();
            size_t cont_mark  = ctx().continue_stack.size();
            compile_block();

            uint32_t cont_target = static_cast<uint32_t>(lines().size());
            while (ctx().continue_stack.size() > cont_mark) {
                patch_jump_target(ctx().continue_stack.back(), cont_target);
                ctx().continue_stack.pop_back();
            }

            if (is_hw_slot(r_idx)) emit(OP_ADD_RI8, slot_to_hw(r_idx), 1);
            else emit(OP_ADD_MEM_I8, r_idx, 1);

            uint8_t ih_back = as_hw(Val{r_idx, false, 0}, 0);
            uint8_t lh_back = as_hw(Val{len_slot, false, 0}, 1);
            emit(OP_CMP_JL, ih_back, lh_back, loop_body);

            uint32_t exit_line = static_cast<uint32_t>(lines().size());
            patch_jump_target(entry_guard, exit_line);
            while (ctx().break_stack.size() > break_mark) {
                patch_jump_target(ctx().break_stack.back(), exit_line);
                ctx().break_stack.pop_back();
            }
            free_hidden_slot(len_slot);
            free_hidden_slot(arr_slot);
            return;
        }

        uint8_t r_var = get_var(var_name);
        ctx().var_defined.insert(var_name);
        match(Tok::In);

        if (match(Tok::Range)) {
            match(Tok::LParen);
            last_len_ident.clear();
            Val e1 = expr();
            Val start_val{0, true, 0, -1, TY_INT, true};
            Val stop_val;
            Val step_val{0, true, 1, -1, TY_INT, true};
            std::string stop_len_arr;
            if (match(Tok::Comma)) {
                start_val = e1;
                last_len_ident.clear();
                stop_val = expr();
                stop_len_arr = last_len_ident;
                if (match(Tok::Comma)) step_val = expr();
            } else {
                stop_val = e1;
                stop_len_arr = last_len_ident;
            }
            match(Tok::RParen); match(Tok::Colon);
            ctx().var_types[var_name] = TY_INT;

            bool step_is_one = (step_val.is_const && step_val.imm == 1);
            bool loop_u31 = start_val.u31 && stop_val.u31 && step_is_one;
            bool triv_small = (start_val.is_const && stop_val.is_const && (stop_val.imm - start_val.imm) < 4096);

            if (step_is_one && (explicit_pfor || !triv_small)) {
                std::vector<std::string> captures, reductions;
                size_t body_end = 0;
                if (analyze_for_parallel(cur, var_name, explicit_pfor, captures, reductions, body_end)) {
                    compile_pfor_worker(cur, var_name, loop_u31, start_val, stop_val, captures, reductions);
                    return;
                }
            }

            store_val_to_slot(r_var, start_val);
            invalidate_u31_in_block(cur, var_name);
            ctx().slot_u31[r_var] = loop_u31;
            if (step_is_one && !stop_len_arr.empty() && start_val.is_const && start_val.imm == 0) {
                ctx().bounded_arr_var[var_name] = stop_len_arr;
            }

            bool neg_step = (step_val.is_const && step_val.imm < 0);
            bool const_stop = (stop_val.is_const && stop_val.imm >= INT32_MIN && stop_val.imm <= INT32_MAX);
            uint8_t stop_slot = 0, step_slot = 0;
            uint32_t entry_guard = 0;
            if (const_stop) {
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                entry_guard = emit(neg_step ? OP_CMP_RI_JLE : OP_CMP_RI_JGE, vh,
                                   static_cast<uint32_t>(static_cast<int32_t>(stop_val.imm)), 0);
            } else {
                stop_slot = alloc_hidden_slot();
                store_val_to_slot(stop_slot, stop_val);
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh = as_hw(Val{stop_slot, false, 0}, 1);
                entry_guard = emit(neg_step ? OP_CMP_JLE : OP_CMP_JGE, vh, sh, 0);
            }
            if (!step_val.is_const) {
                step_slot = alloc_hidden_slot();
                store_val_to_slot(step_slot, step_val);
            }

            uint32_t loop_body = static_cast<uint32_t>(lines().size());
            size_t break_mark = ctx().break_stack.size();
            size_t cont_mark  = ctx().continue_stack.size();
            compile_block();
            ctx().bounded_arr_var.erase(var_name);

            uint32_t cont_target = static_cast<uint32_t>(lines().size());
            while (ctx().continue_stack.size() > cont_mark) {
                patch_jump_target(ctx().continue_stack.back(), cont_target);
                ctx().continue_stack.pop_back();
            }

            if (step_val.is_const && step_val.imm >= -128 && step_val.imm <= 127) {
                if (is_hw_slot(r_var)) emit(OP_ADD_RI8, slot_to_hw(r_var), static_cast<uint8_t>(static_cast<int8_t>(step_val.imm)));
                else emit(OP_ADD_MEM_I8, r_var, static_cast<uint8_t>(static_cast<int8_t>(step_val.imm)));
            } else {
                uint8_t dh = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh = step_val.is_const ? as_hw(step_val, 1) : as_hw(Val{step_slot, false, 0}, 1);
                emit(OP_ADD_RR, dh, sh);
                commit_dst(r_var, dh);
            }

            if (const_stop) {
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                emit(neg_step ? OP_CMP_RI_JG : OP_CMP_RI_JL, vh,
                     static_cast<uint32_t>(static_cast<int32_t>(stop_val.imm)), loop_body);
            } else {
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh = as_hw(Val{stop_slot, false, 0}, 1);
                emit(neg_step ? OP_CMP_JG : OP_CMP_JL, vh, sh, loop_body);
                free_hidden_slot(stop_slot);
            }
            if (!step_val.is_const) free_hidden_slot(step_slot);

            uint32_t exit_line = static_cast<uint32_t>(lines().size());
            patch_jump_target(entry_guard, exit_line);

            while (ctx().break_stack.size() > break_mark) {
                patch_jump_target(ctx().break_stack.back(), exit_line);
                ctx().break_stack.pop_back();
            }
            return;
        }

        // General iteration: list / dict (keys) / str / str8 (chars)
        Val iter_v = expr();
        std::string iter_name = last_expr_ident;
        match(Tok::Colon);

        ValType elem_ty = TY_INT;
        int elem_cls = -1;
        if (iter_v.type == TY_DICT) {
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            uint8_t ah = as_hw(iter_v, 1);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_dict_keys));
            commit_dst(tmp, dh);
            iter_v = Val{tmp, false, 0, -1, TY_LIST};
            if (!iter_name.empty() && ctx().dict_key_types.count(iter_name)) {
                elem_ty = ctx().dict_key_types[iter_name];
            }
        } else if (iter_v.type == TY_STR) {
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            uint8_t ah = as_hw(iter_v, 1);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_str_chars));
            commit_dst(tmp, dh);
            iter_v = Val{tmp, false, 0, -1, TY_LIST};
            elem_ty = TY_STR8;
        } else if (iter_v.type == TY_STR8) {
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            uint8_t ah = as_hw(iter_v, 1);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_str8_chars));
            commit_dst(tmp, dh);
            iter_v = Val{tmp, false, 0, -1, TY_LIST};
            elem_ty = TY_STR8;
        } else if (!iter_name.empty()) {
            if (ctx().list_elem_types.count(iter_name)) elem_ty = ctx().list_elem_types[iter_name];
            if (ctx().list_elem_cls.count(iter_name))   elem_cls = ctx().list_elem_cls[iter_name];
        }

        ctx().var_types[var_name] = elem_ty;
        if (elem_cls >= 0) ctx().var_cls[var_name] = elem_cls;

        uint8_t arr_slot = alloc_hidden_slot();
        uint8_t idx_slot = alloc_hidden_slot();
        uint8_t len_slot = alloc_hidden_slot();

        store_val_to_slot(arr_slot, iter_v);
        store_val_to_slot(idx_slot, Val{0, true, 0});

        uint8_t ah_len = as_hw(Val{arr_slot, false, 0}, 1);
        uint8_t lh_len = dst_hw(len_slot, 0);
        emit(OP_LEN_ARR, lh_len, ah_len);
        commit_dst(len_slot, lh_len);

        uint8_t ih_cmp  = as_hw(Val{idx_slot, false, 0}, 0);
        uint8_t lh_cmp  = as_hw(Val{len_slot, false, 0}, 1);
        uint32_t entry_guard = emit(OP_CMP_JGE, ih_cmp, lh_cmp, 0);

        uint32_t loop_body = static_cast<uint32_t>(lines().size());
        uint8_t ah_get = as_hw(Val{arr_slot, false, 0}, 0);
        uint8_t ih_get = as_hw(Val{idx_slot, false, 0}, 1);
        uint8_t vh_get = dst_hw(r_var, 0);
        emit(OP_ARR_GET, vh_get, ah_get, ih_get);
        if (elem_ty == TY_FLOAT) {
            auto [xs, is_xr] = get_xmm_var(var_name);
            emit(OP_GP2X, is_xr ? xs : 0, vh_get);
            if (!is_xr) emit(OP_XSTORE_MEM, xs, 0);
        } else {
            commit_dst(r_var, vh_get);
        }

        invalidate_u31_in_block(cur, var_name);
        ctx().slot_u31[r_var] = false;

        size_t break_mark = ctx().break_stack.size();
        size_t cont_mark  = ctx().continue_stack.size();
        compile_block();

        uint32_t cont_target = static_cast<uint32_t>(lines().size());
        while (ctx().continue_stack.size() > cont_mark) {
            patch_jump_target(ctx().continue_stack.back(), cont_target);
            ctx().continue_stack.pop_back();
        }

        if (is_hw_slot(idx_slot)) emit(OP_ADD_RI8, slot_to_hw(idx_slot), 1);
        else emit(OP_ADD_MEM_I8, idx_slot, 1);

        uint8_t ih_back = as_hw(Val{idx_slot, false, 0}, 0);
        uint8_t lh_back = as_hw(Val{len_slot, false, 0}, 1);
        emit(OP_CMP_JL, ih_back, lh_back, loop_body);

        uint32_t exit_line = static_cast<uint32_t>(lines().size());
        patch_jump_target(entry_guard, exit_line);

        while (ctx().break_stack.size() > break_mark) {
            patch_jump_target(ctx().break_stack.back(), exit_line);
            ctx().break_stack.pop_back();
        }

        free_hidden_slot(len_slot);
        free_hidden_slot(idx_slot);
        free_hidden_slot(arr_slot);
        return;
    }

    if (match(Tok::If)) {
        std::vector<uint32_t> end_jmps;
        while (true) {
            uint32_t jf = compile_cond_jump(false, 0);
            match(Tok::Colon);

            compile_block();
            skip_newlines();

            if (peek().type == Tok::Elif || peek().type == Tok::Else) {
                end_jmps.push_back(emit(OP_JMP, 0));
            }
            patch_jump_target(jf, static_cast<uint32_t>(lines().size()));

            if (match(Tok::Elif)) continue;
            if (match(Tok::Else)) {
                match(Tok::Colon);
                compile_block();
            }
            break;
        }
        uint32_t end_line = static_cast<uint32_t>(lines().size());
        for (uint32_t j : end_jmps) patch_jump_target(j, end_line);
        return;
    }

    if (match(Tok::Break)) {
        ctx().break_stack.push_back(emit(OP_JMP, 0));
        return;
    }

    if (match(Tok::Continue)) {
        ctx().continue_stack.push_back(emit(OP_JMP, 0));
        return;
    }

    if (match(Tok::Print)) {
        match(Tok::LParen);
        bool first = true;
        std::string end_str = "\n";
        while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
            if (peek().type == Tok::Ident && peek().text == "end" && peek(1).type == Tok::Assign) {
                advance(); advance();
                if (peek().type == Tok::StrLit) end_str = advance().text;
                else expr();
                match(Tok::Comma);
                continue;
            }
            if (!first) emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(&gsl_bridge_print_sp));
            first = false;
            if (peek().type == Tok::StrLit &&
                peek(1).type != Tok::Plus && peek(1).type != Tok::LBracket) {
                std::string s = advance().text;
                if (s.size() <= 8) {
                    emit_load_imm_hw(0, pack_str8(s));
                    emit(OP_PRINT_I64, 0, reinterpret_cast<uint64_t>(&gsl_bridge_print_str8));
                } else {
                    const char* sp = intern_str(s);
                    emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
                }
            } else {
                Val v = expr();
                if (v.type == TY_FLOAT) {
                    uint8_t xr = as_xmm(v, 0);
                    emit(OP_X2GP, 0, xr);
                    emit(OP_PRINT_I64, 0, reinterpret_cast<uint64_t>(&gsl_bridge_print_f64));
                } else if (v.type == TY_NONE) {
                    emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(&gsl_bridge_print_none));
                } else {
                    uint8_t vh = as_hw(v, 0);
                    if (v.type == TY_BOOL)      emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_bool));
                    else if (v.type == TY_STR8) emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_str8));
                    else if (v.type == TY_STR)  emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_str_arr));
                    else if (v.type == TY_LIST) emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_list));
                    else if (v.type == TY_DICT) emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_dict));
                    else                        emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_i64));
                }
            }
            match(Tok::Comma);
        }
        match(Tok::RParen);
        if (end_str == "\n") {
            emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(&gsl_bridge_print_nl));
        } else if (!end_str.empty()) {
            const char* ep = intern_str(end_str);
            emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(ep), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
        }
        return;
    }

    // Tuple assignment: a, b = ...
    if (t == Tok::Ident && peek(1).type == Tok::Comma) {
        std::vector<std::string> targets;
        targets.push_back(advance().text);
        while (match(Tok::Comma)) {
            if (peek().type == Tok::Ident) targets.push_back(advance().text);
        }
        if (match(Tok::Assign)) {
            std::vector<Val> rhs_vals;
            rhs_vals.push_back(expr());
            while (match(Tok::Comma)) rhs_vals.push_back(expr());

            if (rhs_vals.size() == 1 && targets.size() > 1) {
                Val tup = rhs_vals[0];
                for (size_t k = 0; k < targets.size(); ++k) {
                    const std::string& nm = targets[k];
                    ctx().var_defined.insert(nm);
                    uint8_t ds = get_var(nm);
                    ctx().var_types[nm] = TY_INT;
                    uint8_t ah = as_hw(tup, 0);
                    uint8_t ih = as_hw(Val{0, true, static_cast<int64_t>(k)}, 1);
                    uint8_t dh = dst_hw(ds, 0);
                    emit(OP_ARR_GET_CHK, dh, ah, ih);
                    commit_dst(ds, dh);
                }
            } else {
                // Evaluate into temp slots first so `a, b = b, a` works safely
                std::vector<uint8_t> tmp_slots;
                for (size_t k = 0; k < targets.size() && k < rhs_vals.size(); ++k) {
                    if (rhs_vals[k].type == TY_FLOAT) {
                        uint8_t tx = alloc_xtemp();
                        store_xmm_val(tx, true, rhs_vals[k]);
                        tmp_slots.push_back(tx);
                    } else {
                        uint8_t ts = alloc_hidden_slot();
                        store_val_to_slot(ts, rhs_vals[k]);
                        tmp_slots.push_back(ts);
                    }
                }
                for (size_t k = 0; k < targets.size() && k < tmp_slots.size(); ++k) {
                    const std::string& nm = targets[k];
                    ctx().var_defined.insert(nm);
                    const Val& rv = rhs_vals[k];
                    ctx().var_types[nm] = rv.type;
                    if (rv.cls_idx >= 0) ctx().var_cls[nm] = rv.cls_idx;
                    if (rv.type == TY_FLOAT) {
                        auto [xs, is_xr] = get_xmm_var(nm);
                        store_xmm_val(xs, is_xr, Val{tmp_slots[k], false, 0, -1, TY_FLOAT, false, true});
                    } else {
                        uint8_t ds = get_var(nm);
                        store_val_to_slot(ds, Val{tmp_slots[k], false, 0, rv.cls_idx, rv.type, rv.u31});
                        free_hidden_slot(tmp_slots[k]);
                    }
                }
            }
            return;
        }
    }

    if (t == Tok::Ident) {
        if (peek(1).type == Tok::LBracket) {
            std::string name = advance().text;
            if (!ctx().var_defined.count(name)) warn_undefined_var(name);

            if (ctx().unrolled_dicts.count(name)) {
                match(Tok::LBracket);
                size_t ki = cur;
                std::string kid; Val kv;
                parse_const_dict_key_at(ki, kid, kv);
                cur = ki;
                match(Tok::RBracket);
                auto& ud = ctx().unrolled_dicts[name];
                auto& ent = ud.entries[kid];
                if (match(Tok::Assign)) {
                    Val rhs = expr();
                    if (rhs.type == TY_FLOAT) {
                        if (!ent.is_xmm) {
                            auto [xs, is_xr] = get_xmm_var("__ud_" + name + "_" + kid);
                            ent.slot = xs;
                            ent.is_xmm = is_xr;
                        }
                        store_xmm_val(ent.slot, ent.is_xmm, rhs);
                    } else {
                        if (ent.slot == 0 && !ent.present) ent.slot = alloc_slot_from(ctx());
                        ent.is_xmm = false;
                        store_val_to_slot(ent.slot, rhs);
                        ctx().slot_u31[ent.slot] = rhs.u31;
                    }
                    ent.type = rhs.type;
                    if (!ent.present) { ent.present = true; ++ud.const_len; }
                } else if (match(Tok::PlusAssign) || match(Tok::MinusAssign)) {
                    bool is_sub = (toks[cur - 1].type == Tok::MinusAssign);
                    Val rhs = expr();
                    if (ent.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                        uint8_t rx = as_xmm(rhs, 1);
                        if (ent.is_xmm) emit(is_sub ? OP_XSUB_RR : OP_XADD_RR, ent.slot, rx);
                        else { emit(OP_XLOAD_MEM, 0, ent.slot); emit(is_sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx); emit(OP_XSTORE_MEM, ent.slot, 0); }
                        ent.type = TY_FLOAT;
                    } else {
                        uint8_t dh = as_hw(Val{ent.slot, false, 0}, 0);
                        uint8_t rh = as_hw(rhs, 1);
                        emit(is_sub ? OP_SUB_RR : OP_ADD_RR, dh, rh);
                        commit_dst(ent.slot, dh);
                        ctx().slot_u31[ent.slot] = false;
                    }
                }
                return;
            }

            uint8_t arr_slot = get_var(name);
            ValType vty = ctx().var_types.count(name) ? ctx().var_types[name] : TY_INT;
            match(Tok::LBracket);
            Val idx = expr();
            match(Tok::RBracket);

            if (vty == TY_DICT) {
                if (match(Tok::Assign)) {
                    Val rhs = expr();
                    if (idx.type == TY_FLOAT) idx = Val{0, true, static_cast<int64_t>(canonical_dict_key_bits(idx)), -1, TY_FLOAT};
                    ctx().dict_val_types[name] = rhs.type;
                    ctx().dict_key_types[name] = idx.type;
                    uint8_t dh = alloc_temp();
                    uint8_t dhw = dst_hw(dh, 0);
                    uint8_t mh = as_hw(Val{arr_slot, false, 0}, 1);
                    uint8_t kh = as_hw(idx, 2);
                    uint8_t vh = as_hw(rhs, 3);
                    emit(OP_CALL_I64_3, dhw, mh, kh, vh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_set));
                } else if (match(Tok::PlusAssign) || match(Tok::MinusAssign)) {
                    bool is_sub = (toks[cur - 1].type == Tok::MinusAssign);
                    Val rhs = expr();
                    ValType dvty = ctx().dict_val_types.count(name) ? ctx().dict_val_types[name] : TY_INT;
                    uint8_t cur_v = alloc_temp();
                    uint8_t ch = dst_hw(cur_v, 0);
                    uint8_t mh = as_hw(Val{arr_slot, false, 0}, 1);
                    uint8_t kh = as_hw(idx, 2);
                    emit(OP_CALL_I64_2, ch, mh, kh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_get));
                    commit_dst(cur_v, ch);
                    if (dvty == TY_FLOAT || rhs.type == TY_FLOAT) {
                        ctx().dict_val_types[name] = TY_FLOAT;
                        emit(OP_GP2X, 0, ch);
                        uint8_t rx = as_xmm(rhs, 1);
                        emit(is_sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx);
                        emit(OP_X2GP, 2, 0);
                        uint8_t mh2 = as_hw(Val{arr_slot, false, 0}, 1);
                        uint8_t kh2 = as_hw(idx, 3);
                        emit(OP_CALL_I64_3, ch, mh2, kh2, 2, reinterpret_cast<uint64_t>(&gsl_bridge_dict_set));
                    } else {
                        uint8_t rh = as_hw(rhs, 1);
                        emit(is_sub ? OP_SUB_RR : OP_ADD_RR, ch, rh);
                        commit_dst(cur_v, ch);
                        uint8_t mh2 = as_hw(Val{arr_slot, false, 0}, 1);
                        uint8_t kh2 = as_hw(idx, 2);
                        uint8_t vh2 = as_hw(Val{cur_v, false, 0}, 3);
                        emit(OP_CALL_I64_3, ch, mh2, kh2, vh2, reinterpret_cast<uint64_t>(&gsl_bridge_dict_set));
                    }
                }
                return;
            }

            bool in_b = is_proven_inbounds(idx, name);
            if (match(Tok::Assign)) {
                Val rhs = expr();
                uint8_t ah = as_hw(Val{arr_slot, false, 0}, 0);
                uint8_t ih = as_hw(idx, 1);
                uint8_t sh = as_hw(rhs, 2);
                emit(in_b ? OP_ARR_SET : OP_ARR_SET_CHK, ah, ih, sh);
            } else if (match(Tok::PlusAssign) || match(Tok::MinusAssign)) {
                bool is_sub = (toks[cur - 1].type == Tok::MinusAssign);
                Val rhs = expr();
                uint8_t ah = as_hw(Val{arr_slot, false, 0}, 0);
                uint8_t ih = as_hw(idx, 1);
                uint8_t cur_v = alloc_temp();
                uint8_t ch = dst_hw(cur_v, 2);
                emit(in_b ? OP_ARR_GET : OP_ARR_GET_CHK, ch, ah, ih);
                uint8_t rh = as_hw(rhs, 1);
                emit(is_sub ? OP_SUB_RR : OP_ADD_RR, ch, rh);
                ah = as_hw(Val{arr_slot, false, 0}, 0);
                ih = as_hw(idx, 1);
                emit(in_b ? OP_ARR_SET : OP_ARR_SET_CHK, ah, ih, ch);
            }
            return;
        }

        if (peek(1).type == Tok::Dot) {
            std::string obj_name = advance().text;

            // Check module-qualified call or attribute: mod.fn(...) / mod.var = ...
            if (module_aliases.count(obj_name)) {
                expr();
                return;
            }

            if (!ctx().var_defined.count(obj_name)) warn_undefined_var(obj_name);
            Val cur_obj{ get_var(obj_name), false, 0,
                         ctx().var_cls.count(obj_name) ? ctx().var_cls[obj_name] : -1,
                         ctx().var_types.count(obj_name) ? ctx().var_types[obj_name] : TY_INT };

            advance(); // '.'
            std::string member = advance().text;

            // Walk chained attributes `a.b.c ...` while followed by `.`
            while (peek().type == Tok::Dot) {
                if (cur_obj.cls_idx >= 0) {
                    int fi = classes[cur_obj.cls_idx].find_field(member);
                    if (fi >= 0) {
                        const auto& fld = classes[cur_obj.cls_idx].fields[fi];
                        uint8_t tmp = alloc_temp();
                        uint8_t ph = as_hw(cur_obj, 0);
                        uint8_t dh = dst_hw(tmp, 0);
                        emit(OP_LOAD_PTR_OFF, dh, ph, fld.slot_off);
                        commit_dst(tmp, dh);
                        cur_obj = Val{tmp, false, 0, -1, fld.val_type};
                    }
                } else {
                    uint8_t tmp = alloc_temp();
                    uint8_t dh = dst_hw(tmp, 0);
                    uint8_t ph = as_hw(cur_obj, 1);
                    uint8_t ah = as_hw(Val{0, true, get_attr_id(member)}, 2);
                    emit(OP_CALL_I64_2, dh, ph, ah, reinterpret_cast<uint64_t>(&gsl_bridge_obj_get_dyn));
                    commit_dst(tmp, dh);
                    cur_obj = Val{tmp, false, 0, -1, TY_INT};
                }
                advance(); // '.'
                member = advance().text;
            }

            if (match(Tok::LParen)) {
                emit_method_call(cur_obj, obj_name, member, -1);
                return;
            }
            if (match(Tok::LBracket)) {
                Val idx = expr();
                match(Tok::RBracket);
                match(Tok::Assign);
                Val rhs = expr();
                int fi = (cur_obj.cls_idx >= 0) ? classes[cur_obj.cls_idx].find_field(member) : -1;
                if (fi >= 0) {
                    const auto& fld = classes[cur_obj.cls_idx].fields[fi];
                    Val bv = apply_bias_sub(rhs, fld.bias);
                    uint8_t ph = as_hw(cur_obj, 0);
                    if (fld.kind == FLD_PBIT_ARR) {
                        uint64_t mask = (fld.bit_cnt >= 64) ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
                        if (idx.is_const) {
                            uint8_t vh = as_hw(bv, 1);
                            uint8_t bpos = static_cast<uint8_t>(fld.bit_pos + idx.imm * fld.bit_cnt);
                            emit(OP_SET_BIT_CONST, ph, fld.slot_off, bpos, mask, vh);
                        } else {
                            uint8_t ih = as_hw(idx, 1);
                            uint8_t vh = as_hw(bv, 2);
                            uint64_t meta = static_cast<uint64_t>(fld.bit_pos) |
                                            (static_cast<uint64_t>(fld.bit_cnt) << 8) |
                                            (static_cast<uint64_t>(fld.slot_off) << 16);
                            emit(OP_PBIT_SET, ph, ih, vh, meta, mask);
                        }
                    } else if (fld.kind == FLD_ARR) {
                        uint8_t base_r = alloc_temp();
                        uint8_t bh = dst_hw(base_r, 0);
                        if (bh != ph) emit(OP_MOV_RR, bh, ph);
                        if (fld.slot_off) emit(OP_ADD_RI32, bh, static_cast<uint32_t>(fld.slot_off * 8));
                        uint8_t ih = as_hw(idx, 1);
                        uint8_t vh = as_hw(bv, 2);
                        emit(OP_ARR_SET, bh, ih, vh);
                    } else {
                        uint8_t ih = as_hw(idx, 1);
                        uint8_t vh = as_hw(bv, 2);
                        emit(OP_PTR_ARR_SET, ph, fld.slot_off, ih, vh);
                    }
                }
                return;
            }
            if (match(Tok::Assign)) {
                if (cur_obj.cls_idx >= 0) {
                    auto& fld = get_or_add_field(cur_obj.cls_idx, member);
                    if (peek().type == Tok::LBracket && (fld.kind == FLD_PBIT_ARR || fld.kind == FLD_ARR)) {
                        std::vector<int64_t> elems;
                        parse_list_literal_consts(elems);
                        uint8_t ph = as_hw(cur_obj, 0);
                        for (size_t i = 0; i < elems.size(); ++i) {
                            Val ev{0, true, elems[i]};
                            Val bv = apply_bias_sub(ev, fld.bias);
                            uint8_t vh = as_hw(bv, 1);
                            if (fld.kind == FLD_PBIT_ARR) {
                                uint64_t mask = (fld.bit_cnt >= 64) ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
                                emit(OP_SET_BIT_CONST, ph, fld.slot_off, static_cast<uint8_t>(fld.bit_pos + i * fld.bit_cnt), mask, vh);
                            } else {
                                emit(OP_STORE_PTR_OFF, ph, fld.slot_off + i, vh);
                            }
                        }
                        return;
                    }
                    Val rhs = expr();
                    uint8_t ph = as_hw(cur_obj, 0);
                    emit_field_set_const(ph, fld, rhs);
                } else {
                    Val rhs = expr();
                    uint8_t tmp = alloc_temp();
                    uint8_t dh = dst_hw(tmp, 0);
                    uint8_t ph = as_hw(cur_obj, 1);
                    uint8_t ah = as_hw(Val{0, true, get_attr_id(member)}, 2);
                    uint8_t vh = as_hw(rhs, 3);
                    emit(OP_CALL_I64_3, dh, ph, ah, vh, reinterpret_cast<uint64_t>(&gsl_bridge_obj_set_dyn));
                }
                return;
            }
            if (match(Tok::PlusAssign) || match(Tok::MinusAssign)) {
                bool is_sub = (toks[cur - 1].type == Tok::MinusAssign);
                Val rhs = expr();
                if (cur_obj.cls_idx >= 0) {
                    auto& fld = get_or_add_field(cur_obj.cls_idx, member);
                    uint8_t ph = as_hw(cur_obj, 0);
                    uint8_t cur_v = alloc_temp();
                    uint8_t ch = dst_hw(cur_v, 1);
                    emit(OP_LOAD_PTR_OFF, ch, ph, fld.slot_off);
                    if (fld.val_type == TY_FLOAT || rhs.type == TY_FLOAT) {
                        fld.val_type = TY_FLOAT;
                        emit(OP_GP2X, 0, ch);
                        uint8_t rx = as_xmm(rhs, 1);
                        emit(is_sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx);
                        emit(OP_X2GP, 1, 0);
                        emit(OP_STORE_PTR_OFF, ph, fld.slot_off, 1);
                    } else {
                        uint8_t rh = as_hw(rhs, 2);
                        emit(is_sub ? OP_SUB_RR : OP_ADD_RR, ch, rh);
                        emit(OP_STORE_PTR_OFF, ph, fld.slot_off, ch);
                    }
                }
                return;
            }
            return;
        }

        if (peek(1).type == Tok::Assign) {
            std::string name = advance().text;
            advance();
            ctx().var_defined.insert(name);
            const_list_lens.erase(name);

            if (peek().type == Tok::LBrace) {
                std::unordered_set<std::string> ukeys;
                bool len_static = true;
                if (can_unroll_dict(name, cur, ukeys, len_static)) {
                    advance();
                    UnrolledDict ud;
                    ud.len_known = len_static;
                    for (const auto& k : ukeys) {
                        ud.entries[k] = UnrolledDictEntry{ alloc_slot_from(ctx()), TY_INT, false, false };
                    }
                    while (peek().type != Tok::RBrace && peek().type != Tok::Eof) {
                        size_t ki = cur;
                        std::string kid; Val kv;
                        parse_const_dict_key_at(ki, kid, kv);
                        cur = ki;
                        match(Tok::Colon);
                        Val val = expr();
                        auto& ent = ud.entries[kid];
                        if (val.type == TY_FLOAT) {
                            auto [xs, is_xr] = get_xmm_var("__ud_" + name + "_" + kid);
                            ent.slot = xs;
                            ent.is_xmm = is_xr;
                            store_xmm_val(xs, is_xr, val);
                        } else {
                            store_val_to_slot(ent.slot, val);
                            ctx().slot_u31[ent.slot] = val.u31;
                        }
                        ent.type = val.type;
                        if (!ent.present) { ent.present = true; ++ud.const_len; }
                        match(Tok::Comma);
                    }
                    match(Tok::RBrace);
                    ctx().unrolled_dicts[name] = std::move(ud);
                    ctx().var_types[name] = TY_DICT;
                    return;
                }
            }
            ctx().unrolled_dicts.erase(name);

            if (peek().type == Tok::LBracket) {
                size_t scan = cur + 1;
                int bd = 1;
                int64_t commas = 0;
                bool has_elem = false;
                bool is_comp = false;
                while (scan < toks.size() && bd > 0) {
                    if (toks[scan].type == Tok::LBracket) ++bd;
                    else if (toks[scan].type == Tok::RBracket) --bd;
                    else if (bd == 1 && toks[scan].type == Tok::For) is_comp = true;
                    else if (bd == 1 && toks[scan].type == Tok::Comma) ++commas;
                    else if (bd == 1) has_elem = true;
                    ++scan;
                }
                if (!is_comp) {
                    if (scan < toks.size() && toks[scan].type == Tok::Star && scan + 1 < toks.size() && toks[scan + 1].type == Tok::IntLit && commas == 0 && has_elem) {
                        const_list_lens[name] = toks[scan + 1].val;
                    } else if (scan >= cur + 1 && (scan >= toks.size() || toks[scan].type != Tok::Star)) {
                        const_list_lens[name] = has_elem ? (commas + 1) : 0;
                    }
                }
            }

            bool already_xmm = (ctx().var_types.count(name) && ctx().var_types[name] == TY_FLOAT &&
                                ctx().xmm_var_slots.count(name));
            Val v;
            if (already_xmm) {
                auto [xs, is_xr] = get_xmm_var(name);
                v = expr(is_xr ? static_cast<int>(xs) : -1, is_xr);
            } else {
                uint8_t dst = get_var(name);
                v = expr(dst, false);
            }
            if (v.cls_idx >= 0) ctx().var_cls[name] = v.cls_idx;
            ctx().var_types[name] = v.type;
            if (v.type == TY_FLOAT) {
                auto [xs, is_xr] = get_xmm_var(name);
                store_xmm_val(xs, is_xr, v);
            } else {
                uint8_t dst = get_var(name);
                ctx().slot_u31[dst] = v.u31;
                store_val_to_slot(dst, v);
            }
            return;
        }

        if (peek(1).type == Tok::PlusAssign || peek(1).type == Tok::MinusAssign) {
            bool is_sub = (peek(1).type == Tok::MinusAssign);
            std::string name = advance().text;
            advance();
            if (!ctx().var_defined.count(name)) warn_undefined_var(name);
            uint8_t dst = get_var(name);
            ValType dty = ctx().var_types.count(name) ? ctx().var_types[name] : TY_INT;
            ctx().slot_u31[dst] = false;
            Val rhs = expr();

            if ((dty == TY_STR || dty == TY_STR8 || rhs.type == TY_STR || rhs.type == TY_STR8) && !is_sub) {
                Val ls = promote_to_str(Val{dst, false, 0, -1, dty});
                Val rs = promote_to_str(rhs);
                ctx().var_types[name] = TY_STR;
                uint8_t dh = dst_hw(dst, 0);
                uint8_t ah = as_hw(ls, 1);
                uint8_t bh = as_hw(rs, 2);
                emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_str_cat));
                commit_dst(dst, dh);
                return;
            }

            if (dty == TY_FLOAT || rhs.type == TY_FLOAT) {
                auto [xs, is_xr] = get_xmm_var(name);
                if (dty != TY_FLOAT) {
                    Val lhs_f = promote_to_float(Val{dst, false, 0, -1, dty});
                    store_xmm_val(xs, is_xr, lhs_f);
                }
                ctx().var_types[name] = TY_FLOAT;
                uint8_t rx = as_xmm(rhs, 1);
                if (is_xr) emit(is_sub ? OP_XSUB_RR : OP_XADD_RR, xs, rx);
                else { emit(OP_XLOAD_MEM, 0, xs); emit(is_sub ? OP_XSUB_RR : OP_XADD_RR, 0, rx); emit(OP_XSTORE_MEM, xs, 0); }
                return;
            }

            if (rhs.is_const) {
                int64_t delta = is_sub ? -rhs.imm : rhs.imm;
                if (delta >= -128 && delta <= 127) {
                    if (is_hw_slot(dst)) emit(OP_ADD_RI8, slot_to_hw(dst), static_cast<uint8_t>(static_cast<int8_t>(delta)));
                    else emit(OP_ADD_MEM_I8, dst, static_cast<uint8_t>(static_cast<int8_t>(delta)));
                    return;
                }
                if (delta >= INT32_MIN && delta <= INT32_MAX) {
                    uint8_t dh = as_hw(Val{dst, false, 0}, 0);
                    emit(OP_ADD_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(delta)));
                    commit_dst(dst, dh);
                    return;
                }
            }
            uint8_t dh = as_hw(Val{dst, false, 0}, 0);
            uint8_t rh = as_hw(rhs, 1);
            emit(is_sub ? OP_SUB_RR : OP_ADD_RR, dh, rh);
            commit_dst(dst, dh);
            return;
        }

        if (peek(1).type == Tok::LParen) {
            expr();
            return;
        }
    }

    advance();
}

inline void Compiler::parse_list_literal_consts(std::vector<int64_t>& out) {
    match(Tok::LBracket);
    while (peek().type != Tok::RBracket && peek().type != Tok::Eof) {
        out.push_back(parse_signed_int());
        match(Tok::Comma);
    }
    match(Tok::RBracket);
    if (match(Tok::Star)) {
        int64_t rep = advance().val;
        std::vector<int64_t> base = out;
        out.clear();
        for (int64_t i = 0; i < rep; ++i) out.insert(out.end(), base.begin(), base.end());
    }
}

inline void Compiler::patch_jump_target(uint32_t line_idx, uint32_t target_line) {
    uint8_t op = lines()[line_idx].opcodes[0];
    if (op == OP_JMP) lines()[line_idx].operands[0] = target_line;
    else if (op == OP_TEST_JZ || op == OP_TEST_JNZ ||
             op == OP_FTEST_JZ || op == OP_FTEST_JNZ ||
             op == OP_XTEST_JZ || op == OP_XTEST_JNZ) lines()[line_idx].operands[1] = target_line;
    else if (op == OP_MOD_Z_JMP || op == OP_MOD_NZ_JMP) lines()[line_idx].operands[4] = target_line;
    else if (op == OP_MOD_Z_JMP_FAST || op == OP_MOD_NZ_JMP_FAST) lines()[line_idx].operands[3] = target_line;
    else lines()[line_idx].operands[2] = target_line;
}

inline uint32_t Compiler::compile_cond_jump(bool jump_if_true, uint32_t target_line) {
    Val lhs = additive();
    Tok op = peek().type;
    bool is_not_in = (op == Tok::Not && peek(1).type == Tok::In);
    if (op == Tok::In || is_not_in) {
        if (is_not_in) advance();
        advance();
        bool want_true = is_not_in ? !jump_if_true : jump_if_true;
        if (peek().type == Tok::Ident && ctx().unrolled_dicts.count(peek().text)) {
            std::string dname = advance().text;
            const auto& ud = ctx().unrolled_dicts[dname];
            std::string kid = (lhs.type == TY_FLOAT) ? ("f:" + std::to_string(canonical_dict_key_bits(lhs))) :
                              (lhs.type == TY_STR8)  ? ("s:" + std::string(reinterpret_cast<const char*>(&lhs.imm),
                                                       static_cast<size_t>(gsl_bridge_len_str8(static_cast<uint64_t>(lhs.imm))))) :
                              ("i:" + std::to_string(lhs.imm));
            bool found = ud.entries.count(kid) && ud.entries.at(kid).present;
            uint8_t ch = as_hw(Val{0, true, found ? 1 : 0}, 0);
            return emit(want_true ? OP_TEST_JNZ : OP_TEST_JZ, ch, target_line);
        }
        Val rhs = additive();
        uint8_t tmp = alloc_temp();
        uint8_t dh = dst_hw(tmp, 0);
        if (rhs.type == TY_DICT) {
            if (lhs.type == TY_FLOAT) lhs = Val{0, true, static_cast<int64_t>(canonical_dict_key_bits(lhs)), -1, TY_FLOAT};
            uint8_t ah = as_hw(rhs, 1);
            uint8_t bh = as_hw(lhs, 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_has));
        } else if (rhs.type == TY_STR || rhs.type == TY_STR8) {
            Val ls = promote_to_str(lhs);
            Val rs = promote_to_str(rhs);
            uint8_t ah = as_hw(ls, 1);
            uint8_t bh = as_hw(rs, 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_str_in));
        } else {
            uint8_t ah = as_hw(rhs, 1);
            uint8_t bh = as_hw(lhs, 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_list_has));
        }
        commit_dst(tmp, dh);
        uint8_t ch = as_hw(Val{tmp, false, 0}, 0);
        return emit(want_true ? OP_TEST_JNZ : OP_TEST_JZ, ch, target_line);
    }

    if (op == Tok::Is) {
        advance();
        bool is_not = match(Tok::Not);
        Val rhs = additive();
        uint8_t lh = as_hw(lhs, 0);
        uint8_t rh = as_hw(rhs, 1);
        bool want_eq = is_not ? !jump_if_true : jump_if_true;
        return emit(want_eq ? OP_CMP_JE : OP_CMP_JNE, lh, rh, target_line);
    }

    if ((op == Tok::Eq || op == Tok::Ne || op == Tok::Lt ||
         op == Tok::Le || op == Tok::Gt || op == Tok::Ge) &&
        peek(1).type != Tok::And && peek(1).type != Tok::Or) {
        advance();
        Val rhs = additive();
        if (peek().type != Tok::And && peek().type != Tok::Or) {
            if ((lhs.type == TY_STR || rhs.type == TY_STR) && (op == Tok::Eq || op == Tok::Ne)) {
                bool want_eq = (op == Tok::Eq) ? jump_if_true : !jump_if_true;
                uint8_t tmp = alloc_temp();
                uint8_t dh = dst_hw(tmp, 0);
                if (lhs.type == TY_STR && rhs.type == TY_STR) {
                    uint8_t ah = as_hw(lhs, 1);
                    uint8_t bh = as_hw(rhs, 2);
                    emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_str_eq));
                } else {
                    Val sp = (lhs.type == TY_STR) ? lhs : rhs;
                    Val s8 = (lhs.type == TY_STR) ? rhs : lhs;
                    uint8_t ah = as_hw(sp, 1);
                    uint8_t bh = as_hw(s8, 2);
                    emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_str_eq_str8));
                }
                commit_dst(tmp, dh);
                uint8_t ch = as_hw(Val{tmp, false, 0}, 0);
                return emit(want_eq ? OP_TEST_JNZ : OP_TEST_JZ, ch, target_line);
            }

            if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                uint8_t lx = as_xmm(lhs, 0);
                uint8_t rx = as_xmm(rhs, 1);
                uint8_t jop;
                if (jump_if_true) {
                    jop = (op == Tok::Eq) ? OP_XCMP_JE  : (op == Tok::Ne) ? OP_XCMP_JNE :
                          (op == Tok::Lt) ? OP_XCMP_JB  : (op == Tok::Le) ? OP_XCMP_JBE :
                          (op == Tok::Gt) ? OP_XCMP_JA  : OP_XCMP_JAE;
                } else {
                    jop = (op == Tok::Eq) ? OP_XCMP_JNE : (op == Tok::Ne) ? OP_XCMP_JE  :
                          (op == Tok::Lt) ? OP_XCMP_JAE : (op == Tok::Le) ? OP_XCMP_JA  :
                          (op == Tok::Gt) ? OP_XCMP_JBE : OP_XCMP_JB;
                }
                return emit(jop, lx, rx, target_line);
            }

            if (rhs.is_const && rhs.imm == 0 && (op == Tok::Eq || op == Tok::Ne)) {
                bool test_nz = (op == Tok::Eq) ? !jump_if_true : jump_if_true;
                if (!lhs.is_const && is_hw_slot(lhs.slot) && !lines().empty()) {
                    auto& prev = lines().back();
                    if ((prev.opcodes[0] == OP_MOD_CONST_U32 || prev.opcodes[0] == OP_MOD_CONST_U32_FAST) &&
                        prev.operands[0] == slot_to_hw(lhs.slot)) {
                        bool is_fast = (prev.opcodes[0] == OP_MOD_CONST_U32_FAST);
                        uint64_t r_a = prev.operands[1];
                        uint32_t C = static_cast<uint32_t>(prev.operands[2]);
                        if ((C & 1u) == 1u && C >= 3u) {
                            uint32_t inv = C;
                            for (int k = 0; k < 4; ++k) inv *= 2u - C * inv;
                            uint32_t max_q = 0xFFFFFFFFu / C;
                            if (is_fast) {
                                prev.opcodes[0] = test_nz ? OP_MOD_NZ_JMP_FAST : OP_MOD_Z_JMP_FAST;
                                prev.operands[0] = r_a;
                                prev.operands[1] = inv;
                                prev.operands[2] = max_q;
                                prev.operands[3] = target_line;
                            } else {
                                prev.opcodes[0] = test_nz ? OP_MOD_NZ_JMP : OP_MOD_Z_JMP;
                                prev.operands[0] = r_a;
                                prev.operands[1] = C;
                                prev.operands[2] = inv;
                                prev.operands[3] = max_q;
                                prev.operands[4] = target_line;
                            }
                            return static_cast<uint32_t>(lines().size() - 1);
                        }
                    } else if ((prev.opcodes[0] == OP_MOD_POW2_U32 || prev.opcodes[0] == OP_MOD_POW2_U32_FAST) &&
                               prev.operands[0] == slot_to_hw(lhs.slot)) {
                        uint64_t r_a = prev.operands[1];
                        uint64_t mask = prev.operands[2];
                        prev.opcodes[0] = test_nz ? OP_TEST_MASK_JNZ : OP_TEST_MASK_JZ;
                        prev.operands[0] = r_a;
                        prev.operands[1] = mask;
                        prev.operands[2] = target_line;
                        return static_cast<uint32_t>(lines().size() - 1);
                    }
                }
                uint8_t lh = as_hw(lhs, 0);
                return emit(test_nz ? OP_TEST_JNZ : OP_TEST_JZ, lh, target_line);
            }
            if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) {
                uint8_t lh = as_hw(lhs, 0);
                uint8_t jop;
                if (jump_if_true) {
                    jop = (op == Tok::Eq) ? OP_CMP_RI_JE  : (op == Tok::Ne) ? OP_CMP_RI_JNE :
                          (op == Tok::Lt) ? OP_CMP_RI_JL  : (op == Tok::Le) ? OP_CMP_RI_JLE :
                          (op == Tok::Gt) ? OP_CMP_RI_JG  : OP_CMP_RI_JGE;
                } else {
                    jop = (op == Tok::Eq) ? OP_CMP_RI_JNE : (op == Tok::Ne) ? OP_CMP_RI_JE  :
                          (op == Tok::Lt) ? OP_CMP_RI_JGE : (op == Tok::Le) ? OP_CMP_RI_JG  :
                          (op == Tok::Gt) ? OP_CMP_RI_JLE : OP_CMP_RI_JL;
                }
                return emit(jop, lh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm)), target_line);
            }
            uint8_t lh = as_hw(lhs, 0);
            uint8_t rh = as_hw(rhs, 1);
            uint8_t jop;
            if (jump_if_true) {
                jop = (op == Tok::Eq) ? OP_CMP_JE  : (op == Tok::Ne) ? OP_CMP_JNE :
                      (op == Tok::Lt) ? OP_CMP_JL  : (op == Tok::Le) ? OP_CMP_JLE :
                      (op == Tok::Gt) ? OP_CMP_JG  : OP_CMP_JGE;
            } else {
                jop = (op == Tok::Eq) ? OP_CMP_JNE : (op == Tok::Ne) ? OP_CMP_JE  :
                      (op == Tok::Lt) ? OP_CMP_JGE : (op == Tok::Le) ? OP_CMP_JG  :
                      (op == Tok::Gt) ? OP_CMP_JLE : OP_CMP_JL;
            }
            return emit(jop, lh, rh, target_line);
        }
        uint8_t tmp = alloc_temp();
        uint8_t dh = dst_hw(tmp, 0);
        if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            uint8_t sop = (op == Tok::Eq) ? OP_XSET_EQ : (op == Tok::Ne) ? OP_XSET_NE :
                          (op == Tok::Lt) ? OP_XSET_LT : (op == Tok::Le) ? OP_XSET_LE :
                          (op == Tok::Gt) ? OP_XSET_GT : OP_XSET_GE;
            emit(sop, dh, lx, rx);
        } else {
            uint8_t lh = as_hw(lhs, 0);
            uint8_t rh = as_hw(rhs, 1);
            if (!rhs.is_const && dh == rh) dh = 0;
            uint8_t sop = (op == Tok::Eq) ? OP_SET_EQ : (op == Tok::Ne) ? OP_SET_NE :
                          (op == Tok::Lt) ? OP_SET_LT : (op == Tok::Le) ? OP_SET_LE :
                          (op == Tok::Gt) ? OP_SET_GT : OP_SET_GE;
            emit(sop, dh, lh, rh);
        }
        if (is_hw_slot(tmp) && dh != slot_to_hw(tmp)) emit(OP_MOV_RR, slot_to_hw(tmp), dh);
        else commit_dst(tmp, dh);
        lhs = Val{tmp, false, 0, -1, TY_INT, true};
    }

    while (peek().type == Tok::And || peek().type == Tok::Or) {
        bool is_and = (advance().type == Tok::And);
        uint8_t tmp = alloc_temp();
        store_val_to_slot(tmp, lhs);
        uint8_t th = as_hw(Val{tmp, false, 0}, 0);
        uint32_t short_jmp = emit(
            (lhs.type == TY_FLOAT) ? (is_and ? OP_FTEST_JZ : OP_FTEST_JNZ) : (is_and ? OP_TEST_JZ : OP_TEST_JNZ),
            th, 0);
        Val rhs = comparison();
        store_val_to_slot(tmp, rhs);
        patch_jump_target(short_jmp, static_cast<uint32_t>(lines().size()));
        lhs = Val{tmp, false, 0, -1, rhs.type, rhs.u31};
    }

    if (lhs.type == TY_FLOAT) {
        uint8_t cx = as_xmm(lhs, 1);
        return emit(jump_if_true ? OP_XTEST_JNZ : OP_XTEST_JZ, cx, target_line);
    }
    uint8_t ch = as_hw(lhs, 0);
    return emit(jump_if_true ? OP_TEST_JNZ : OP_TEST_JZ, ch, target_line);
}

} // namespace Geemeth