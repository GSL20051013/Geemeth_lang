#pragma once
#include "frontend_compiler.hpp"

namespace Geemeth {

inline void Compiler::statement() {
    reset_temps();
    skip_newlines();
    Tok t = peek().type;

    if (t == Tok::Class) { compile_class(); return; }
    if (t == Tok::Def)   { compile_def(-1); return; }

    if (match(Tok::Return)) {
        if (peek().type == Tok::Newline || peek().type == Tok::Dedent || peek().type == Tok::Eof) {
            emit(OP_RET_VOID);
        } else {
            Val r = expr();
            uint8_t rh = as_hw(r, 0);
            emit(OP_RET_VAL, rh);
        }
        return;
    }

    if (match(Tok::Pass)) return;

    if (match(Tok::While)) {
        size_t cond_tok_pos = cur;
        uint32_t entry_guard = compile_cond_jump(false, 0);
        match(Tok::Colon);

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

    if (match(Tok::For)) {
        std::string var_name = advance().text;
        uint8_t r_var = get_var(var_name);
        match(Tok::In);

        if (match(Tok::Range)) {
            match(Tok::LParen);
            Val e1 = expr();
            Val stop_val;
            if (match(Tok::Comma)) {
                store_val_to_slot(r_var, e1);
                stop_val = expr();
            } else {
                store_val_to_slot(r_var, Val{0, true, 0});
                stop_val = e1;
            }
            match(Tok::RParen); match(Tok::Colon);
            ctx().var_types[var_name] = TY_INT;

            bool const_stop = (stop_val.is_const && stop_val.imm >= INT32_MIN && stop_val.imm <= INT32_MAX);
            uint8_t stop_slot = 0;
            uint32_t entry_guard = 0;
            if (const_stop) {
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                entry_guard = emit(OP_CMP_RI_JGE, vh, static_cast<uint32_t>(static_cast<int32_t>(stop_val.imm)), 0);
            } else {
                stop_slot = ctx().next_var_slot++;
                store_val_to_slot(stop_slot, stop_val);
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh = as_hw(Val{stop_slot, false, 0}, 1);
                entry_guard = emit(OP_CMP_JGE, vh, sh, 0);
            }

            uint32_t loop_body = static_cast<uint32_t>(lines().size());
            size_t break_mark = ctx().break_stack.size();
            size_t cont_mark  = ctx().continue_stack.size();
            compile_block();

            uint32_t cont_target = static_cast<uint32_t>(lines().size());
            while (ctx().continue_stack.size() > cont_mark) {
                patch_jump_target(ctx().continue_stack.back(), cont_target);
                ctx().continue_stack.pop_back();
            }

            if (is_hw_slot(r_var)) emit(OP_ADD_RI8, slot_to_hw(r_var), 1);
            else emit(OP_ADD_MEM_I8, r_var, 1);

            if (const_stop) {
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                emit(OP_CMP_RI_JL, vh, static_cast<uint32_t>(static_cast<int32_t>(stop_val.imm)), loop_body);
            } else {
                uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh = as_hw(Val{stop_slot, false, 0}, 1);
                emit(OP_CMP_JL, vh, sh, loop_body);
            }

            uint32_t exit_line = static_cast<uint32_t>(lines().size());
            patch_jump_target(entry_guard, exit_line);

            while (ctx().break_stack.size() > break_mark) {
                patch_jump_target(ctx().break_stack.back(), exit_line);
                ctx().break_stack.pop_back();
            }
            return;
        }

        // General list iteration: for x in <list_expr>:
        Val list_v = expr();
        match(Tok::Colon);

        uint8_t arr_slot = ctx().next_var_slot++;
        uint8_t idx_slot = ctx().next_var_slot++;
        uint8_t len_slot = ctx().next_var_slot++;

        store_val_to_slot(arr_slot, list_v);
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
        commit_dst(r_var, vh_get);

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
        while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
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
                uint8_t vh = as_hw(v, 0);
                if (v.type == TY_FLOAT) {
                    emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_f64));
                } else if (v.type == TY_STR8) {
                    emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_str8));
                } else if (v.type == TY_STR_PTR) {
                    emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
                } else {
                    emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_i64));
                }
            }
            match(Tok::Comma);
        }
        match(Tok::RParen);
        emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(&gsl_bridge_print_nl));
        return;
    }

    if (t == Tok::Ident) {
        if (peek(1).type == Tok::LBracket) {
            std::string name = advance().text;
            uint8_t arr_slot = get_var(name);
            match(Tok::LBracket);
            Val idx = expr();
            match(Tok::RBracket);
            if (match(Tok::Assign)) {
                Val rhs = expr();
                uint8_t ah = as_hw(Val{arr_slot, false, 0}, 0);
                uint8_t ih = as_hw(idx, 1);
                uint8_t sh = as_hw(rhs, 2);
                emit(OP_ARR_SET, ah, ih, sh);
            } else if (match(Tok::PlusAssign) || match(Tok::MinusAssign)) {
                bool is_sub = (toks[cur - 1].type == Tok::MinusAssign);
                Val rhs = expr();
                uint8_t ah = as_hw(Val{arr_slot, false, 0}, 0);
                uint8_t ih = as_hw(idx, 1);
                uint8_t cur_v = alloc_temp();
                uint8_t ch = dst_hw(cur_v, 2);
                emit(OP_ARR_GET, ch, ah, ih);
                uint8_t rh = as_hw(rhs, 1);
                emit(is_sub ? OP_SUB_RR : OP_ADD_RR, ch, rh);
                ah = as_hw(Val{arr_slot, false, 0}, 0);
                ih = as_hw(idx, 1);
                emit(OP_ARR_SET, ah, ih, ch);
            }
            return;
        }

        if (peek(1).type == Tok::Dot) {
            std::string obj_name = advance().text;
            uint8_t obj_slot = get_var(obj_name);
            int cls_idx = ctx().var_cls.count(obj_name) ? ctx().var_cls[obj_name] : -1;
            advance(); // '.'
            std::string member = advance().text;

            if (match(Tok::LParen)) {
                emit_method_call(Val{obj_slot, false, 0, cls_idx}, member, -1);
                return;
            }
            if (match(Tok::LBracket)) {
                Val idx = expr();
                match(Tok::RBracket);
                match(Tok::Assign);
                Val rhs = expr();
                int fi = (cls_idx >= 0) ? classes[cls_idx].find_field(member) : -1;
                if (fi >= 0) {
                    const auto& fld = classes[cls_idx].fields[fi];
                    Val bv = apply_bias_sub(rhs, fld.bias);
                    uint8_t ph = as_hw(Val{obj_slot, false, 0}, 0);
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
                        uint8_t list_ptr = alloc_temp();
                        uint8_t lh = dst_hw(list_ptr, 0);
                        emit(OP_LOAD_PTR_OFF, lh, ph, fld.slot_off);
                        commit_dst(list_ptr, lh);
                        uint8_t ah = as_hw(Val{list_ptr, false, 0}, 0);
                        uint8_t ih = as_hw(idx, 1);
                        uint8_t vh = as_hw(bv, 2);
                        emit(OP_ARR_SET, ah, ih, vh);
                    }
                }
                return;
            }
            if (match(Tok::Assign) && cls_idx >= 0) {
                auto& fld = get_or_add_field(cls_idx, member);
                if (peek().type == Tok::LBracket && (fld.kind == FLD_PBIT_ARR || fld.kind == FLD_ARR)) {
                    std::vector<int64_t> elems;
                    parse_list_literal_consts(elems);
                    uint8_t ph = as_hw(Val{obj_slot, false, 0}, 0);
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
                uint8_t ph = as_hw(Val{obj_slot, false, 0}, 0);
                emit_field_set_const(ph, fld, rhs);
                return;
            }
            return;
        }

        if (peek(1).type == Tok::Assign) {
            std::string name = advance().text;
            advance();
            uint8_t dst = get_var(name);
            Val v = expr(dst);
            if (v.cls_idx >= 0) ctx().var_cls[name] = v.cls_idx;
            ctx().var_types[name] = v.type;
            store_val_to_slot(dst, v);
            return;
        }

        if (peek(1).type == Tok::PlusAssign || peek(1).type == Tok::MinusAssign) {
            bool is_sub = (peek(1).type == Tok::MinusAssign);
            std::string name = advance().text;
            advance();
            uint8_t dst = get_var(name);
            ValType dty = ctx().var_types.count(name) ? ctx().var_types[name] : TY_INT;
            Val rhs = expr();

            if (dty == TY_STR8 && rhs.type == TY_STR8 && !is_sub) {
                uint8_t dh = dst_hw(dst, 0);
                uint8_t lh = as_hw(Val{dst, false, 0, -1, TY_STR8}, 1);
                uint8_t rh = as_hw(rhs, 2);
                emit(OP_CALL_I64_2, dh, lh, rh, reinterpret_cast<uint64_t>(&gsl_bridge_concat_str8));
                commit_dst(dst, dh);
                return;
            }

            if (dty == TY_FLOAT || rhs.type == TY_FLOAT) {
                Val lhs_f = promote_to_float(Val{dst, false, 0, -1, dty});
                Val rhs_f = promote_to_float(rhs);
                ctx().var_types[name] = TY_FLOAT;
                uint8_t lh = as_hw(lhs_f, 1);
                uint8_t rh = as_hw(rhs_f, 2);
                uint8_t dh = dst_hw(dst, 0);
                emit(is_sub ? OP_FSUB_RR : OP_FADD_RR, dh, lh, rh);
                commit_dst(dst, dh);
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
             op == OP_FTEST_JZ || op == OP_FTEST_JNZ) lines()[line_idx].operands[1] = target_line;
    else if (op == OP_MOD_Z_JMP || op == OP_MOD_NZ_JMP) lines()[line_idx].operands[4] = target_line;
    else lines()[line_idx].operands[2] = target_line;
}

inline uint32_t Compiler::compile_cond_jump(bool jump_if_true, uint32_t target_line) {
    Val lhs = additive();
    Tok op = peek().type;
    if ((op == Tok::Eq || op == Tok::Ne || op == Tok::Lt ||
         op == Tok::Le || op == Tok::Gt || op == Tok::Ge) &&
        peek(1).type != Tok::And && peek(1).type != Tok::Or) {
        advance();
        Val rhs = additive();
        if (peek().type != Tok::And && peek().type != Tok::Or) {
            if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
                lhs = promote_to_float(lhs);
                rhs = promote_to_float(rhs);
                uint8_t lh = as_hw(lhs, 0);
                uint8_t rh = as_hw(rhs, 1);
                uint8_t jop;
                if (jump_if_true) {
                    jop = (op == Tok::Eq) ? OP_FCMP_JE  : (op == Tok::Ne) ? OP_FCMP_JNE :
                          (op == Tok::Lt) ? OP_FCMP_JB  : (op == Tok::Le) ? OP_FCMP_JBE :
                          (op == Tok::Gt) ? OP_FCMP_JA  : OP_FCMP_JAE;
                } else {
                    jop = (op == Tok::Eq) ? OP_FCMP_JNE : (op == Tok::Ne) ? OP_FCMP_JE  :
                          (op == Tok::Lt) ? OP_FCMP_JAE : (op == Tok::Le) ? OP_FCMP_JA  :
                          (op == Tok::Gt) ? OP_FCMP_JBE : OP_FCMP_JB;
                }
                return emit(jop, lh, rh, target_line);
            }

            if (rhs.is_const && rhs.imm == 0 && (op == Tok::Eq || op == Tok::Ne)) {
                bool test_nz = (op == Tok::Eq) ? !jump_if_true : jump_if_true;
                if (!lhs.is_const && is_hw_slot(lhs.slot) && !lines().empty()) {
                    auto& prev = lines().back();
                    if (prev.opcodes[0] == OP_MOD_CONST_U32 && prev.operands[0] == slot_to_hw(lhs.slot)) {
                        uint64_t r_a = prev.operands[1];
                        uint32_t C = static_cast<uint32_t>(prev.operands[2]);
                        if ((C & 1u) == 1u && C >= 3u) {
                            uint32_t inv = C;
                            for (int k = 0; k < 4; ++k) inv *= 2u - C * inv;
                            uint32_t max_q = 0xFFFFFFFFu / C;
                            prev.opcodes[0] = test_nz ? OP_MOD_NZ_JMP : OP_MOD_Z_JMP;
                            prev.operands[0] = r_a;
                            prev.operands[1] = C;
                            prev.operands[2] = inv;
                            prev.operands[3] = max_q;
                            prev.operands[4] = target_line;
                            return static_cast<uint32_t>(lines().size() - 1);
                        }
                    } else if (prev.opcodes[0] == OP_MOD_POW2_U32 && prev.operands[0] == slot_to_hw(lhs.slot)) {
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
            lhs = promote_to_float(lhs);
            rhs = promote_to_float(rhs);
            uint8_t lh = as_hw(lhs, 1);
            uint8_t rh = as_hw(rhs, 2);
            if (!rhs.is_const && dh == rh) dh = 0;
            uint8_t sop = (op == Tok::Eq) ? OP_FSET_EQ : (op == Tok::Ne) ? OP_FSET_NE :
                          (op == Tok::Lt) ? OP_FSET_LT : (op == Tok::Le) ? OP_FSET_LE :
                          (op == Tok::Gt) ? OP_FSET_GT : OP_FSET_GE;
            emit(sop, dh, lh, rh);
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
        lhs = Val{tmp, false, 0, -1, TY_INT};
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
        lhs = Val{tmp, false, 0, -1, rhs.type};
    }

    uint8_t ch = as_hw(lhs, 0);
    if (lhs.type == TY_FLOAT) {
        return emit(jump_if_true ? OP_FTEST_JNZ : OP_FTEST_JZ, ch, target_line);
    }
    return emit(jump_if_true ? OP_TEST_JNZ : OP_TEST_JZ, ch, target_line);
}

} // namespace Geemeth