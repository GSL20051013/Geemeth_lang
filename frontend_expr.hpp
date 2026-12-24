#pragma once
#include "frontend_compiler.hpp"

namespace Geemeth {

inline Val Compiler::emit_native_module_call(const std::string& mod_name, const std::string& mname,
                                             const std::vector<Val>& args, int target_slot, bool target_is_xmm) {
    auto call_f1 = [&](auto fn_ptr) -> Val {
        Val fx = promote_to_float(args.empty() ? Val{0, true, 0, -1, TY_FLOAT} : args[0]);
        uint8_t tmp = alloc_temp();
        uint8_t dh = dst_hw(tmp, 0);
        uint8_t ah = as_hw(fx, 1);
        emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(fn_ptr));
        uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
        emit(OP_GP2X, dx, dh);
        return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    };
    auto call_f2 = [&](auto fn_ptr) -> Val {
        Val fa = promote_to_float(args.size() > 0 ? args[0] : Val{0, true, 0, -1, TY_FLOAT});
        Val fb = promote_to_float(args.size() > 1 ? args[1] : Val{0, true, 0, -1, TY_FLOAT});
        uint8_t tmp = alloc_temp();
        uint8_t dh = dst_hw(tmp, 0);
        uint8_t ah = as_hw(fa, 1);
        uint8_t bh = as_hw(fb, 2);
        emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(fn_ptr));
        uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
        emit(OP_GP2X, dx, dh);
        return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    };

    if (mod_name == "math") {
        if (mname == "sqrt" && !args.empty()) {
            Val fx = promote_to_float(args[0]);
            if (fx.is_const) return Val{0, true, std::bit_cast<int64_t>(std::sqrt(std::bit_cast<double>(fx.imm))), -1, TY_FLOAT};
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            uint8_t ax = as_xmm(fx, 0);
            emit(OP_XSQRT_R, dx, ax);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }
        if (mname == "sin")   return call_f1(&gsl_bridge_math_sin);
        if (mname == "cos")   return call_f1(&gsl_bridge_math_cos);
        if (mname == "tan")   return call_f1(&gsl_bridge_math_tan);
        if (mname == "asin")  return call_f1(&gsl_bridge_math_asin);
        if (mname == "acos")  return call_f1(&gsl_bridge_math_acos);
        if (mname == "atan")  return call_f1(&gsl_bridge_math_atan);
        if (mname == "atan2") return call_f2(&gsl_bridge_math_atan2);
        if (mname == "log")   return call_f1(&gsl_bridge_math_log);
        if (mname == "log10") return call_f1(&gsl_bridge_math_log10);
        if (mname == "exp")   return call_f1(&gsl_bridge_math_exp);
        if (mname == "pow")   return call_f2(&gsl_bridge_pow_f64);
        if (mname == "fabs")  return call_f1(&gsl_bridge_math_fabs);
        if (mname == "floor" || mname == "ceil") {
            Val fx = promote_to_float(args.empty() ? Val{0, true, 0, -1, TY_FLOAT} : args[0]);
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            uint8_t ah = as_hw(fx, 1);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(mname == "floor" ? &gsl_bridge_math_floor : &gsl_bridge_math_ceil));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
    } else if (mod_name == "time") {
        if (mname == "time" || mname == "perf_counter") {
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_time_now), dh);
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }
        if (mname == "sleep" && !args.empty()) {
            Val fx = promote_to_float(args[0]);
            uint8_t ah = as_hw(fx, 0);
            emit(OP_PRINT_I64, ah, reinterpret_cast<uint64_t>(&gsl_bridge_time_sleep));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
    } else if (mod_name == "random") {
        if (mname == "random") {
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_rand_f64), dh);
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }
        if (mname == "randint" && args.size() >= 2) {
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            uint8_t ah = as_hw(args[0], 1);
            uint8_t bh = as_hw(args[1], 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_randint));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        if (mname == "seed" && !args.empty()) {
            uint8_t ah = as_hw(args[0], 0);
            emit(OP_PRINT_I64, ah, reinterpret_cast<uint64_t>(&gsl_bridge_rand_seed));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
    } else if (mod_name == "sys") {
        if (mname == "exit") {
            Val code = args.empty() ? Val{0, true, 0} : args[0];
            uint8_t ah = as_hw(code, 0);
            emit(OP_PRINT_I64, ah, reinterpret_cast<uint64_t>(&gsl_bridge_sys_exit));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
    }
    return Val{0, true, 0};
}

inline Val Compiler::emit_call_to_fid(size_t fid, const std::vector<Val>& pos_args,
                                      const std::vector<std::pair<std::string, Val>>& kw_args,
                                      int target_slot, bool target_is_xmm, int rcls, ValType rty) {
    static constexpr uint64_t FRAME_ADV = 192;
    const auto* params_ptr = func_params.count(fid) ? &func_params[fid] : nullptr;
    size_t n_params = params_ptr ? params_ptr->size() : pos_args.size();

    std::vector<Val> final_args(std::max(n_params, pos_args.size()));
    std::vector<bool> bound(final_args.size(), false);
    for (size_t i = 0; i < pos_args.size(); ++i) {
        final_args[i] = pos_args[i];
        bound[i] = true;
    }
    if (params_ptr) {
        for (const auto& [kn, kv] : kw_args) {
            for (size_t i = 0; i < n_params; ++i) {
                if ((*params_ptr)[i].name == kn) {
                    final_args[i] = kv;
                    bound[i] = true;
                    break;
                }
            }
        }
        for (size_t i = 0; i < n_params; ++i) {
            if (!bound[i] && (*params_ptr)[i].has_default) {
                Val dv = (*params_ptr)[i].default_val;
                if (dv.type == TY_STR && dv.slot == 1) {
                    const char* sp = string_arena[static_cast<size_t>(dv.cls_idx)];
                    uint8_t tmp = alloc_temp();
                    uint8_t dh = dst_hw(tmp, 0);
                    uint8_t ah = as_hw(Val{0, true, reinterpret_cast<int64_t>(sp)}, 1);
                    uint8_t bh = as_hw(Val{0, true, dv.imm}, 2);
                    emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&alloc_str_bytes));
                    commit_dst(tmp, dh);
                    final_args[i] = Val{tmp, false, 0, -1, TY_STR, false};
                } else {
                    final_args[i] = dv;
                }
                bound[i] = true;
            }
            if (bound[i] && (*params_ptr)[i].type == TY_STR && final_args[i].type == TY_STR8) {
                final_args[i] = promote_to_str(final_args[i]);
            }
            if (bound[i] && (*params_ptr)[i].type == TY_FLOAT && final_args[i].type != TY_FLOAT) {
                final_args[i] = promote_to_float(final_args[i]);
            }
        }
    }

    for (size_t i = 0; i < final_args.size(); ++i) {
        if (final_args[i].type == TY_FLOAT) {
            uint8_t ax = as_xmm(final_args[i], 0);
            emit(OP_XSTORE_MEM, FRAME_ADV + i, ax);
        } else {
            uint8_t ah = as_hw(final_args[i], 0);
            emit(OP_STORE_MEM, FRAME_ADV + i, ah);
        }
    }

    uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
    if (engine_ptr) {
        uint8_t dh = dst_hw(dst, 0);
        uint64_t fn_slot_addr = engine_ptr->ensure_fn_slot(fid);
        emit(OP_CALL, FRAME_ADV, fn_slot_addr, dh);
        if (rty == TY_FLOAT) {
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, rcls, TY_FLOAT, false, true};
        }
        commit_dst(dst, dh);
    }
    return Val{dst, false, 0, rcls, rty, false};
}

inline Val Compiler::expr(int target_slot, bool target_is_xmm) {
    return ternary(target_slot, target_is_xmm);
}

inline Val Compiler::ternary(int target_slot, bool target_is_xmm) {
    Val lhs = logic_or(target_slot, target_is_xmm);
    if (match(Tok::If)) {
        Val cond = logic_or(-1, false);
        match(Tok::Else);

        bool use_xmm = (lhs.type == TY_FLOAT);
        uint8_t ch = as_hw(cond, 0);
        uint32_t j_false = emit(cond.type == TY_FLOAT ? OP_XTEST_JZ : OP_TEST_JZ, ch, 0);
        if (cond.type == TY_FLOAT) {
            lines().back().operands[0] = as_xmm(cond, 1);
        }

        uint8_t dst_x = use_xmm
            ? ((target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp())
            : 0;
        uint8_t dst_g = (!use_xmm && !target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();

        if (use_xmm) store_xmm_val(dst_x, true, lhs);
        else store_val_to_slot(dst_g, lhs);
        uint32_t j_end = emit(OP_JMP, 0);

        patch_jump_target(j_false, static_cast<uint32_t>(lines().size()));
        Val f_val = ternary(-1, use_xmm);
        if (f_val.type == TY_FLOAT && !use_xmm) {
            // Convert true branch GP to XMM if false branch turned out to be float
            use_xmm = true;
            dst_x = alloc_xtemp();
            store_xmm_val(dst_x, true, f_val);
        } else if (use_xmm) {
            store_xmm_val(dst_x, true, f_val);
        } else {
            store_val_to_slot(dst_g, f_val);
        }
        patch_jump_target(j_end, static_cast<uint32_t>(lines().size()));

        if (use_xmm) return Val{dst_x, false, 0, -1, TY_FLOAT, false, true};
        return Val{dst_g, false, 0, lhs.cls_idx, lhs.type, false};
    }
    return lhs;
}

inline Val Compiler::logic_or(int target_slot, bool target_is_xmm) {
    Val lhs = logic_and(target_slot, target_is_xmm);
    while (match(Tok::Or)) {
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        store_val_to_slot(dst, lhs);
        uint8_t dh = as_hw(Val{dst, false, 0}, 0);
        uint32_t jt = emit(lhs.type == TY_FLOAT ? OP_FTEST_JNZ : OP_TEST_JNZ, dh, 0);
        Val rhs = logic_and(dst, false);
        store_val_to_slot(dst, rhs);
        patch_jump_target(jt, static_cast<uint32_t>(lines().size()));
        lhs = Val{dst, false, 0, -1, rhs.type, lhs.u31 && rhs.u31, false};
    }
    return lhs;
}

inline Val Compiler::logic_and(int target_slot, bool target_is_xmm) {
    Val lhs = logic_not(target_is_xmm ? -1 : target_slot);
    while (match(Tok::And)) {
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        store_val_to_slot(dst, lhs);
        uint8_t dh = as_hw(Val{dst, false, 0}, 0);
        uint32_t jf = emit(lhs.type == TY_FLOAT ? OP_FTEST_JZ : OP_TEST_JZ, dh, 0);
        Val rhs = logic_not(dst);
        store_val_to_slot(dst, rhs);
        patch_jump_target(jf, static_cast<uint32_t>(lines().size()));
        lhs = Val{dst, false, 0, -1, rhs.type, lhs.u31 && rhs.u31, false};
    }
    return lhs;
}

inline Val Compiler::logic_not(int target_slot) {
    if (match(Tok::Not)) {
        Val inner = logic_not(-1);
        if (inner.is_const) {
            bool is_zero = (inner.type == TY_FLOAT) ? (std::bit_cast<double>(inner.imm) == 0.0) : (inner.imm == 0);
            return Val{0, true, is_zero ? 1 : 0, -1, TY_BOOL, true};
        }
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t ih = as_hw(inner, 1);
        uint8_t dh = dst_hw(dst, 0);
        emit(OP_NOT_R, dh, ih);
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_BOOL, true};
    }
    return comparison(target_slot);
}

inline Val Compiler::comparison(int target_slot) {
    Val lhs = additive(target_slot, false);
    Tok op = peek().type;

    bool is_not_in = (op == Tok::Not && peek(1).type == Tok::In);
    if (op == Tok::In || is_not_in) {
        if (is_not_in) advance();
        advance();
        if (peek().type == Tok::Ident && ctx().unrolled_dicts.count(peek().text)) {
            std::string dname = advance().text;
            const auto& ud = ctx().unrolled_dicts[dname];
            std::string kid = (lhs.type == TY_FLOAT) ? ("f:" + std::to_string(canonical_dict_key_bits(lhs))) :
                              (lhs.type == TY_STR8)  ? ("s:" + std::string(reinterpret_cast<const char*>(&lhs.imm),
                                                       static_cast<size_t>(gsl_bridge_len_str8(static_cast<uint64_t>(lhs.imm))))) :
                              ("i:" + std::to_string(lhs.imm));
            bool found = ud.entries.count(kid) && ud.entries.at(kid).present;
            if (is_not_in) found = !found;
            return Val{0, true, found ? 1 : 0, -1, TY_BOOL, true};
        }
        Val rhs = additive(-1, false);
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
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
        if (is_not_in) emit(OP_NOT_R, dh, dh);
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_BOOL, true};
    }

    if (op == Tok::Is) {
        advance();
        bool is_not = match(Tok::Not);
        Val rhs = additive(-1, false);
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t lh = as_hw(lhs, 1);
        uint8_t rh = as_hw(rhs, 2);
        uint8_t dh = dst_hw(dst, 0);
        if (!rhs.is_const && dh == rh) dh = 0;
        emit(is_not ? OP_SET_NE : OP_SET_EQ, dh, lh, rh);
        if (is_hw_slot(dst) && dh != slot_to_hw(dst)) emit(OP_MOV_RR, slot_to_hw(dst), dh);
        else commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_BOOL, true};
    }

    if (op == Tok::Eq || op == Tok::Ne || op == Tok::Lt ||
        op == Tok::Le || op == Tok::Gt || op == Tok::Ge) {
        advance();
        Val rhs = additive(-1, false);

        if ((lhs.type == TY_STR || rhs.type == TY_STR) && (op == Tok::Eq || op == Tok::Ne)) {
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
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
            if (op == Tok::Ne) emit(OP_NOT_R, dh, dh);
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_BOOL, true};
        }

        if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
            if (lhs.is_const && rhs.is_const) {
                double a = (lhs.type == TY_FLOAT) ? std::bit_cast<double>(lhs.imm) : static_cast<double>(lhs.imm);
                double b = (rhs.type == TY_FLOAT) ? std::bit_cast<double>(rhs.imm) : static_cast<double>(rhs.imm);
                bool r = (op == Tok::Eq) ? (a == b) : (op == Tok::Ne) ? (a != b) :
                         (op == Tok::Lt) ? (a < b)  : (op == Tok::Le) ? (a <= b) :
                         (op == Tok::Gt) ? (a > b)  : (a >= b);
                return Val{0, true, r ? 1 : 0, -1, TY_BOOL, true};
            }
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            uint8_t sop = (op == Tok::Eq) ? OP_XSET_EQ : (op == Tok::Ne) ? OP_XSET_NE :
                          (op == Tok::Lt) ? OP_XSET_LT : (op == Tok::Le) ? OP_XSET_LE :
                          (op == Tok::Gt) ? OP_XSET_GT : OP_XSET_GE;
            emit(sop, dh, lx, rx);
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_BOOL, true};
        }

        if (lhs.is_const && rhs.is_const) {
            bool r = (op == Tok::Eq) ? (lhs.imm == rhs.imm) : (op == Tok::Ne) ? (lhs.imm != rhs.imm) :
                     (op == Tok::Lt) ? (lhs.imm < rhs.imm)  : (op == Tok::Le) ? (lhs.imm <= rhs.imm) :
                     (op == Tok::Gt) ? (lhs.imm > rhs.imm)  : (lhs.imm >= rhs.imm);
            return Val{0, true, r ? 1 : 0, -1, TY_BOOL, true};
        }
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t lh = as_hw(lhs, 1);
        uint8_t rh = as_hw(rhs, 2);
        uint8_t dh = dst_hw(dst, 0);
        if (!rhs.is_const && dh == rh) dh = 0;
        uint8_t sop = (op == Tok::Eq) ? OP_SET_EQ : (op == Tok::Ne) ? OP_SET_NE :
                      (op == Tok::Lt) ? OP_SET_LT : (op == Tok::Le) ? OP_SET_LE :
                      (op == Tok::Gt) ? OP_SET_GT : OP_SET_GE;
        emit(sop, dh, lh, rh);
        if (is_hw_slot(dst) && dh != slot_to_hw(dst)) emit(OP_MOV_RR, slot_to_hw(dst), dh);
        else commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_BOOL, true};
    }
    return lhs;
}

inline Val Compiler::additive(int target_slot, bool target_is_xmm) {
    bool has_op = (peek(1).type == Tok::Plus || peek(1).type == Tok::Minus);
    Val lhs = multiplicative(has_op ? -1 : target_slot, has_op ? false : target_is_xmm);
    while (peek().type == Tok::Plus || peek().type == Tok::Minus) {
        Tok op = advance().type;
        Val rhs = multiplicative(-1, false);
        bool more = (peek().type == Tok::Plus || peek().type == Tok::Minus);

        if (op == Tok::Plus && (lhs.type == TY_STR || lhs.type == TY_STR8 || rhs.type == TY_STR || rhs.type == TY_STR8)) {
            if (lhs.type == TY_STR8 && rhs.type == TY_STR8 && lhs.is_const && rhs.is_const) {
                int64_t la = gsl_bridge_len_str8(static_cast<uint64_t>(lhs.imm));
                int64_t lb = gsl_bridge_len_str8(static_cast<uint64_t>(rhs.imm));
                if (la + lb <= 8) {
                    uint64_t r = gsl_bridge_concat_str8(static_cast<uint64_t>(lhs.imm), static_cast<uint64_t>(rhs.imm));
                    lhs = Val{0, true, static_cast<int64_t>(r), -1, TY_STR8, false};
                    continue;
                }
            }
            Val ls = promote_to_str(lhs);
            Val rs = promote_to_str(rhs);
            uint8_t dst = (!more && !target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t lh = as_hw(ls, 1);
            uint8_t rh = as_hw(rs, 2);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_2, dh, lh, rh, reinterpret_cast<uint64_t>(&gsl_bridge_str_cat));
            commit_dst(dst, dh);
            lhs = Val{dst, false, 0, -1, TY_STR, false};
            continue;
        }

        if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
            if (lhs.is_const && rhs.is_const) {
                double a = (lhs.type == TY_FLOAT) ? std::bit_cast<double>(lhs.imm) : static_cast<double>(lhs.imm);
                double b = (rhs.type == TY_FLOAT) ? std::bit_cast<double>(rhs.imm) : static_cast<double>(rhs.imm);
                double r = (op == Tok::Plus) ? (a + b) : (a - b);
                lhs = Val{0, true, std::bit_cast<int64_t>(r), -1, TY_FLOAT, false, false};
                continue;
            }
            uint8_t dx = (!more && target_is_xmm && target_slot >= 3 && target_slot <= 15)
                         ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            uint8_t xop = (op == Tok::Plus) ? OP_XADD_RR : OP_XSUB_RR;
            if (dx == lx) emit(xop, dx, rx);
            else if (dx == rx && op == Tok::Plus) emit(OP_XADD_RR, dx, lx);
            else if (dx == rx) { emit(OP_XMOV_RR, 2, lx); emit(OP_XSUB_RR, 2, rx); emit(OP_XMOV_RR, dx, 2); }
            else { emit(OP_XMOV_RR, dx, lx); emit(xop, dx, rx); }
            lhs = Val{dx, false, 0, -1, TY_FLOAT, false, true};
            continue;
        }

        if (lhs.is_const && rhs.is_const) {
            int64_t r = (op == Tok::Plus) ? (lhs.imm + rhs.imm) : (lhs.imm - rhs.imm);
            lhs = Val{0, true, r, -1, TY_INT, (r >= 0 && r <= 0x7FFFFFFFLL)};
            continue;
        }
        uint8_t dst = (!more && !target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        if (rhs.is_const && rhs.imm >= -128 && rhs.imm <= 127) {
            int8_t d = static_cast<int8_t>(op == Tok::Plus ? rhs.imm : -rhs.imm);
            uint8_t lh = as_hw(lhs, 0);
            uint8_t dh = dst_hw(dst, 0);
            if (dh != lh) emit(OP_MOV_RR, dh, lh);
            emit(OP_ADD_RI8, dh, static_cast<uint8_t>(d));
            commit_dst(dst, dh);
        } else {
            uint8_t lh = as_hw(lhs, 0);
            uint8_t rh = as_hw(rhs, 1);
            uint8_t dh = dst_hw(dst, 0);
            if (op == Tok::Plus) {
                if (dh == lh) emit(OP_ADD_RR, dh, rh);
                else if (dh == rh) emit(OP_ADD_RR, dh, lh);
                else emit(OP_ADD3_RR, dh, lh, rh);
                commit_dst(dst, dh);
            } else {
                bool aliased = (!rhs.is_const && dh == rh);
                uint8_t work_hw = aliased ? 0 : dh;
                if (work_hw != lh) emit(OP_MOV_RR, work_hw, lh);
                emit(OP_SUB_RR, work_hw, rh);
                if (aliased && is_hw_slot(dst)) emit(OP_MOV_RR, dh, work_hw);
                else commit_dst(dst, work_hw);
            }
        }
        lhs = Val{dst, false, 0, -1, TY_INT, false};
    }
    return lhs;
}

inline Val Compiler::multiplicative(int target_slot, bool target_is_xmm) {
    bool has_op = (peek(1).type == Tok::Star || peek(1).type == Tok::Slash ||
                   peek(1).type == Tok::FloorDiv || peek(1).type == Tok::Percent);
    Val lhs = unary(has_op ? -1 : target_slot, has_op ? false : target_is_xmm);
    while (peek().type == Tok::Star || peek().type == Tok::Slash ||
           peek().type == Tok::FloorDiv || peek().type == Tok::Percent) {
        Tok op = advance().type;
        Val rhs = unary(-1, false);
        bool more = (peek().type == Tok::Star || peek().type == Tok::Slash ||
                     peek().type == Tok::FloorDiv || peek().type == Tok::Percent);

        // Compile-time constant divide/mod by zero -> safe warning, no CPU trap
        if ((op == Tok::Slash || op == Tok::FloorDiv || op == Tok::Percent) && rhs.is_const) {
            bool is_zero = (rhs.type == TY_FLOAT) ? (std::bit_cast<double>(rhs.imm) == 0.0) : (rhs.imm == 0);
            if (is_zero) {
                funcs[ctx().fn_id].warnings.push_back(
                    "[Geemeth Warning] ZeroDivisionError: division or modulo by zero (returning 0)");
                if (op == Tok::Slash) return Val{0, true, 0, -1, TY_FLOAT, false};
                return Val{0, true, 0, -1, TY_INT, true};
            }
        }

        // Python `/` (true float division)
        if (op == Tok::Slash) {
            if (lhs.is_const && rhs.is_const) {
                double a = (lhs.type == TY_FLOAT) ? std::bit_cast<double>(lhs.imm) : static_cast<double>(lhs.imm);
                double b = (rhs.type == TY_FLOAT) ? std::bit_cast<double>(rhs.imm) : static_cast<double>(rhs.imm);
                lhs = Val{0, true, std::bit_cast<int64_t>(a / b), -1, TY_FLOAT, false, false};
                continue;
            }
            uint8_t dx = (!more && target_is_xmm && target_slot >= 3 && target_slot <= 15)
                         ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            if (dx == lx) emit(OP_XDIV_RR, dx, rx);
            else if (dx == rx) { emit(OP_XMOV_RR, 2, lx); emit(OP_XDIV_RR, 2, rx); emit(OP_XMOV_RR, dx, 2); }
            else { emit(OP_XMOV_RR, dx, lx); emit(OP_XDIV_RR, dx, rx); }
            lhs = Val{dx, false, 0, -1, TY_FLOAT, false, true};
            continue;
        }

        if ((lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) && op == Tok::Star) {
            if (lhs.is_const && rhs.is_const) {
                double a = (lhs.type == TY_FLOAT) ? std::bit_cast<double>(lhs.imm) : static_cast<double>(lhs.imm);
                double b = (rhs.type == TY_FLOAT) ? std::bit_cast<double>(rhs.imm) : static_cast<double>(rhs.imm);
                lhs = Val{0, true, std::bit_cast<int64_t>(a * b), -1, TY_FLOAT, false, false};
                continue;
            }
            uint8_t dx = (!more && target_is_xmm && target_slot >= 3 && target_slot <= 15)
                         ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            if (dx == lx) emit(OP_XMUL_RR, dx, rx);
            else if (dx == rx) emit(OP_XMUL_RR, dx, lx);
            else { emit(OP_XMOV_RR, dx, lx); emit(OP_XMUL_RR, dx, rx); }
            lhs = Val{dx, false, 0, -1, TY_FLOAT, false, true};
            continue;
        }

        if ((lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) && op == Tok::FloorDiv) {
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            uint8_t tx = alloc_xtemp();
            emit(OP_XMOV_RR, tx, lx);
            emit(OP_XDIV_RR, tx, rx);
            uint8_t dst = (!more && !target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_X2GP, 1, tx);
            emit(OP_CALL_I64_1, dh, 1, reinterpret_cast<uint64_t>(&gsl_bridge_math_floor));
            commit_dst(dst, dh);
            lhs = Val{dst, false, 0, -1, TY_INT, false};
            continue;
        }

        if (lhs.is_const && rhs.is_const && (op == Tok::Star || rhs.imm != 0)) {
            int64_t r = op == Tok::Star ? (lhs.imm * rhs.imm) : (op == Tok::FloorDiv ? lhs.imm / rhs.imm : lhs.imm % rhs.imm);
            lhs = Val{0, true, r, -1, TY_INT, (r >= 0 && r <= 0x7FFFFFFFLL)};
            continue;
        }
        if (rhs.is_const && rhs.imm == 1 && (op == Tok::FloorDiv || op == Tok::Percent)) {
            if (op == Tok::Percent) lhs = Val{0, true, 0, -1, TY_INT, true};
            continue;
        }

        bool res_u31 = false;
        uint8_t dst = (!more && !target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        if (op == Tok::Star) {
            if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) {
                uint8_t lh = as_hw(lhs, 0);
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_MUL_RI32, dh, lh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm)));
                commit_dst(dst, dh);
            } else {
                uint8_t lh = as_hw(lhs, 0);
                uint8_t rh = as_hw(rhs, 1);
                uint8_t dh = dst_hw(dst, 0);
                bool aliased = (!rhs.is_const && dh == rh);
                uint8_t work_hw = aliased ? 0 : dh;
                if (work_hw != lh) emit(OP_MOV_RR, work_hw, lh);
                emit(OP_MUL_RR, work_hw, rh);
                if (aliased && is_hw_slot(dst)) emit(OP_MOV_RR, dh, work_hw);
                else commit_dst(dst, work_hw);
            }
        } else if (op == Tok::Percent && rhs.is_const && rhs.imm >= 2 && rhs.imm < (1LL << 30) &&
                   (static_cast<uint32_t>(rhs.imm) & (static_cast<uint32_t>(rhs.imm) - 1)) == 0) {
            uint32_t C = static_cast<uint32_t>(rhs.imm);
            uint8_t lh = as_hw(lhs, 1);
            uint8_t dh = dst_hw(dst, 1);
            if (lhs.u31) { emit(OP_MOD_POW2_U32_FAST, dh, lh, C - 1u); res_u31 = true; }
            else emit(OP_MOD_POW2_U32, dh, lh, C - 1u, C);
            commit_dst(dst, dh);
        } else if (rhs.is_const && rhs.imm >= 3 && rhs.imm < (1LL << 30) &&
                   (static_cast<uint32_t>(rhs.imm) & (static_cast<uint32_t>(rhs.imm) - 1)) != 0) {
            uint32_t C = static_cast<uint32_t>(rhs.imm);
            uint32_t s = static_cast<uint32_t>(std::bit_width(C) - 1);
            uint32_t k = 32u + s;
            uint32_t M32 = static_cast<uint32_t>(((1ULL << k) + C - 1ULL) / C);
            uint8_t lh = as_hw(lhs, 1);
            uint8_t dh = dst_hw(dst, 1);
            if (lhs.u31) {
                res_u31 = true;
                if (op == Tok::Percent && dh == lh && is_hw_slot(dst)) {
                    emit(OP_MOD_CONST_INPLACE_FAST, lh, C, M32, k);
                } else {
                    emit(op == Tok::FloorDiv ? OP_DIV_CONST_U32_FAST : OP_MOD_CONST_U32_FAST, dh, lh, C, M32, k);
                    commit_dst(dst, dh);
                }
            } else {
                if (op == Tok::Percent && dh == lh && is_hw_slot(dst)) {
                    emit(OP_MOD_CONST_INPLACE, lh, C, M32, k);
                } else {
                    emit(op == Tok::FloorDiv ? OP_DIV_CONST_U32 : OP_MOD_CONST_U32, dh, lh, C, M32, k);
                    commit_dst(dst, dh);
                }
            }
        } else {
            uint8_t lh = as_hw(lhs, 0);
            uint8_t rh = as_hw(rhs, 1);
            uint8_t dh = dst_hw(dst, 1);
            emit(op == Tok::FloorDiv ? OP_DIV_RR : OP_MOD_RR, dh, lh, rh);
            commit_dst(dst, dh);
        }
        lhs = Val{dst, false, 0, -1, TY_INT, res_u31};
    }
    return lhs;
}

inline Val Compiler::unary(int target_slot, bool target_is_xmm) {
    if (match(Tok::Minus)) {
        Val inner = unary(-1, false);
        if (inner.type == TY_FLOAT) {
            if (inner.is_const) {
                double d = -std::bit_cast<double>(inner.imm);
                return Val{0, true, std::bit_cast<int64_t>(d), -1, TY_FLOAT, false, false};
            }
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15)
                         ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            uint8_t ix = as_xmm(inner, 1);
            emit(OP_XNEG_R, dx, ix);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }
        if (inner.is_const) {
            int64_t r = -inner.imm;
            return Val{0, true, r, -1, TY_INT, (r >= 0 && r <= 0x7FFFFFFFLL)};
        }
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t ih = as_hw(inner, 1);
        uint8_t dh = dst_hw(dst, 0);
        emit(OP_NEG_R, dh, ih);
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_INT, false};
    }
    return power(target_slot, target_is_xmm);
}

inline Val Compiler::power(int target_slot, bool target_is_xmm) {
    Val lhs = postfix(target_is_xmm ? -1 : target_slot);
    if (match(Tok::Pow)) {
        Val rhs = unary(-1, false);
        bool use_float = (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT || (rhs.is_const && rhs.imm < 0));
        if (use_float) {
            Val fa = promote_to_float(lhs);
            Val fb = promote_to_float(rhs);
            if (fa.is_const && fb.is_const) {
                double r = std::pow(std::bit_cast<double>(fa.imm), std::bit_cast<double>(fb.imm));
                return Val{0, true, std::bit_cast<int64_t>(r), -1, TY_FLOAT, false, false};
            }
            if (fb.is_const) {
                double e = std::bit_cast<double>(fb.imm);
                if (e == 2.0) {
                    uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                    uint8_t ax = as_xmm(fa, 0);
                    emit(OP_XMOV_RR, dx, ax);
                    emit(OP_XMUL_RR, dx, dx);
                    return Val{dx, false, 0, -1, TY_FLOAT, false, true};
                }
                if (e == 0.5) {
                    uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                    uint8_t ax = as_xmm(fa, 0);
                    emit(OP_XSQRT_R, dx, ax);
                    return Val{dx, false, 0, -1, TY_FLOAT, false, true};
                }
            }
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            uint8_t ah = as_hw(fa, 1);
            uint8_t bh = as_hw(fb, 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_pow_f64));
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }

        if (lhs.is_const && rhs.is_const) {
            int64_t r = gsl_bridge_ipow(lhs.imm, rhs.imm);
            return Val{0, true, r, -1, TY_INT, (r >= 0 && r <= 0x7FFFFFFFLL)};
        }
        if (rhs.is_const) {
            if (rhs.imm == 0) return Val{0, true, 1, -1, TY_INT, true};
            if (rhs.imm == 1) return lhs;
            if (rhs.imm == 2) {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t lh = as_hw(lhs, 0);
                uint8_t dh = dst_hw(dst, 0);
                if (dh != lh) emit(OP_MOV_RR, dh, lh);
                emit(OP_MUL_RR, dh, dh);
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_INT, false};
            }
        }
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        uint8_t ah = as_hw(lhs, 1);
        uint8_t bh = as_hw(rhs, 2);
        emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_ipow));
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_INT, false};
    }
    return lhs;
}

inline Val Compiler::emit_method_call(Val obj, const std::string& obj_name, const std::string& mname, int target_slot) {
    std::vector<Val> args;
    while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
        args.push_back(expr());
        match(Tok::Comma);
    }
    match(Tok::RParen);

    if (obj.type == TY_LIST) {
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        if (mname == "append" && !args.empty()) {
            if (!obj_name.empty()) {
                ctx().list_elem_types[obj_name] = args[0].type;
                if (args[0].cls_idx >= 0) ctx().list_elem_cls[obj_name] = args[0].cls_idx;
                const_list_lens.erase(obj_name);
            }
            uint8_t ah = as_hw(obj, 1);
            uint8_t vh = as_hw(args[0], 2);
            emit(OP_CALL_I64_2, dh, ah, vh, reinterpret_cast<uint64_t>(&gsl_bridge_list_append));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
        if (mname == "pop") {
            if (!obj_name.empty()) const_list_lens.erase(obj_name);
            Val idx = args.empty() ? Val{0, true, -1} : args[0];
            uint8_t ah = as_hw(obj, 1);
            uint8_t ih = as_hw(idx, 2);
            emit(OP_CALL_I64_2, dh, ah, ih, reinterpret_cast<uint64_t>(&gsl_bridge_list_pop));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        if (mname == "clear") {
            if (!obj_name.empty()) const_list_lens.erase(obj_name);
            uint8_t ah = as_hw(obj, 1);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_list_clear));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
        if (mname == "reverse") {
            uint8_t ah = as_hw(obj, 1);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_list_reverse));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
        if (mname == "extend" && !args.empty()) {
            if (!obj_name.empty()) const_list_lens.erase(obj_name);
            uint8_t ah = as_hw(obj, 1);
            uint8_t bh = as_hw(args[0], 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_list_extend));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
        if (mname == "insert" && args.size() >= 2) {
            if (!obj_name.empty()) const_list_lens.erase(obj_name);
            uint8_t ah = as_hw(obj, 1);
            uint8_t ih = as_hw(args[0], 2);
            uint8_t vh = as_hw(args[1], 3);
            emit(OP_CALL_I64_3, dh, ah, ih, vh, reinterpret_cast<uint64_t>(&gsl_bridge_list_insert));
            return Val{0, true, 0, -1, TY_NONE, true};
        }
        if (mname == "count" && !args.empty()) {
            uint8_t ah = as_hw(obj, 1);
            uint8_t vh = as_hw(args[0], 2);
            emit(OP_CALL_I64_2, dh, ah, vh, reinterpret_cast<uint64_t>(&gsl_bridge_list_count));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, true};
        }
        if (mname == "index" && !args.empty()) {
            uint8_t ah = as_hw(obj, 1);
            uint8_t vh = as_hw(args[0], 2);
            emit(OP_CALL_I64_2, dh, ah, vh, reinterpret_cast<uint64_t>(&gsl_bridge_list_index));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        funcs[ctx().fn_id].warnings.push_back(
            "[Geemeth Warning] AttributeError: 'list' object has no attribute '" + mname + "'");
        return Val{0, true, 0};
    }

    if (obj.type == TY_DICT) {
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        if (mname == "get" && !args.empty()) {
            Val k = args[0];
            if (k.type == TY_FLOAT) k = Val{0, true, static_cast<int64_t>(canonical_dict_key_bits(k)), -1, TY_FLOAT};
            Val def_v = (args.size() >= 2) ? args[1] : Val{0, true, 0};
            uint8_t mh = as_hw(obj, 1);
            uint8_t kh = as_hw(k, 2);
            uint8_t vh = as_hw(def_v, 3);
            emit(OP_CALL_I64_3, dh, mh, kh, vh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_get_def));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        if (mname == "pop" && !args.empty()) {
            Val k = args[0];
            if (k.type == TY_FLOAT) k = Val{0, true, static_cast<int64_t>(canonical_dict_key_bits(k)), -1, TY_FLOAT};
            uint8_t mh = as_hw(obj, 1);
            uint8_t kh = as_hw(k, 2);
            emit(OP_CALL_I64_2, dh, mh, kh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_pop));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        if (mname == "keys") {
            uint8_t mh = as_hw(obj, 1);
            emit(OP_CALL_I64_1, dh, mh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_keys));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_LIST, false};
        }
        return Val{0, true, 0};
    }

    if (obj.cls_idx < 0) {
        funcs[ctx().fn_id].warnings.push_back(
            "[Geemeth Warning] AttributeError: object has no method '" + mname + "'");
        return Val{0, true, 0};
    }
    int mi = classes[obj.cls_idx].find_method(mname);
    if (mi < 0) {
        funcs[ctx().fn_id].warnings.push_back(
            "[Geemeth Warning] AttributeError: '" + classes[obj.cls_idx].name + "' has no method '" + mname + "'");
        return Val{0, true, 0};
    }
    const auto& m = classes[obj.cls_idx].methods[mi];
    std::vector<Val> full_args{obj};
    full_args.insert(full_args.end(), args.begin(), args.end());
    return emit_call_to_fid(m.func_id, full_args, {}, target_slot, false, m.ret_cls, m.ret_type);
}

inline Val Compiler::postfix(int target_slot) {
    last_expr_ident.clear();
    if (peek().type == Tok::Ident && module_aliases.count(peek().text) && peek(1).type == Tok::Dot) {
        std::string alias = advance().text;
        advance(); // '.'
        std::string member = advance().text;
        const ModuleInfo& mi = modules[module_aliases[alias]];
        if (mi.is_native) {
            if (mi.name == "math") {
                if (member == "pi")  return Val{0, true, std::bit_cast<int64_t>(3.14159265358979323846), -1, TY_FLOAT};
                if (member == "e")   return Val{0, true, std::bit_cast<int64_t>(2.71828182845904523536), -1, TY_FLOAT};
                if (member == "tau") return Val{0, true, std::bit_cast<int64_t>(6.28318530717958647692), -1, TY_FLOAT};
            }
            if (match(Tok::LParen)) {
                std::vector<Val> args;
                while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                    args.push_back(expr());
                    match(Tok::Comma);
                }
                match(Tok::RParen);
                return emit_native_module_call(mi.name, member, args, target_slot, false);
            }
            return Val{0, true, 0};
        } else {
            if (match(Tok::LParen)) {
                std::vector<Val> pos_args;
                std::vector<std::pair<std::string, Val>> kw_args;
                while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                    if (peek().type == Tok::Ident && peek(1).type == Tok::Assign) {
                        std::string kn = advance().text; advance();
                        kw_args.push_back({kn, expr()});
                    } else {
                        pos_args.push_back(expr());
                    }
                    match(Tok::Comma);
                }
                match(Tok::RParen);
                if (mi.classes.count(member)) {
                    int ci = mi.classes.at(member);
                    uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                    uint8_t dh = dst_hw(dst, 0);
                    if (classes[ci].is_struct) {
                        uint8_t obj_base = ctx().next_obj_slot;
                        ctx().next_obj_slot += std::max<uint8_t>(1, classes[ci].total_slots);
                        emit(OP_LEA_FRAME, dh, obj_base);
                    } else {
                        uint8_t sh = as_hw(Val{0, true, std::max<uint8_t>(1, classes[ci].total_slots)}, 1);
                        emit(OP_CALL_I64_1, dh, sh, reinterpret_cast<uint64_t>(&gsl_bridge_alloc_obj));
                    }
                    commit_dst(dst, dh);
                    int init_m = classes[ci].find_method("__init__");
                    if (init_m >= 0) {
                        std::vector<Val> full{Val{dst, false, 0, ci}};
                        full.insert(full.end(), pos_args.begin(), pos_args.end());
                        emit_call_to_fid(classes[ci].methods[init_m].func_id, full, kw_args, -1, false, -1, TY_NONE);
                    }
                    return Val{dst, false, 0, ci, TY_INT};
                }
                if (mi.funcs.count(member)) {
                    size_t fid = mi.funcs.at(member);
                    return emit_call_to_fid(fid, pos_args, kw_args, target_slot, false, -1, TY_INT);
                }
            } else if (mi.var_slots.count(member)) {
                uint8_t vslot = mi.var_slots.at(member);
                ValType vt = mi.var_types.count(member) ? mi.var_types.at(member) : TY_INT;
                int vcls = mi.var_cls.count(member) ? mi.var_cls.at(member) : -1;
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t ph = as_hw(Val{0, true, reinterpret_cast<int64_t>(mi.mod_ctx)}, 1);
                emit(OP_LOAD_PTR_OFF, dh, ph, vslot);
                if (vt == TY_FLOAT) {
                    uint8_t dx = alloc_xtemp();
                    emit(OP_GP2X, dx, dh);
                    return Val{dx, false, 0, -1, TY_FLOAT, false, true};
                }
                commit_dst(dst, dh);
                return Val{dst, false, 0, vcls, vt, false};
            }
        }
    }

    Val cur_v = primary(target_slot, false);
    std::string cur_ident = last_expr_ident;

    while (peek().type == Tok::Dot || peek().type == Tok::LBracket) {
        if (match(Tok::Dot)) {
            std::string member = advance().text;
            if (match(Tok::LParen)) {
                cur_v = emit_method_call(cur_v, cur_ident, member, target_slot);
                cur_ident.clear();
            } else if (match(Tok::LBracket)) {
                Val idx = expr();
                match(Tok::RBracket);
                int fi = (cur_v.cls_idx >= 0) ? classes[cur_v.cls_idx].find_field(member) : -1;
                if (fi >= 0) {
                    const auto& fld = classes[cur_v.cls_idx].fields[fi];
                    uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                    uint8_t ph = as_hw(cur_v, 0);
                    uint8_t dh = dst_hw(dst, 0);
                    if (fld.kind == FLD_PBIT_ARR) {
                        uint64_t mask = (fld.bit_cnt >= 64) ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
                        if (idx.is_const) {
                            uint8_t bpos = static_cast<uint8_t>(fld.bit_pos + idx.imm * fld.bit_cnt);
                            emit(OP_GET_BIT_CONST, dh, ph, fld.slot_off, bpos, mask);
                        } else {
                            uint8_t ih = as_hw(idx, 1);
                            uint64_t meta = static_cast<uint64_t>(fld.bit_pos) |
                                            (static_cast<uint64_t>(fld.bit_cnt) << 8) |
                                            (static_cast<uint64_t>(fld.slot_off) << 16);
                            emit(OP_PBIT_GET, dh, ph, ih, meta, mask);
                        }
                    } else if (fld.kind == FLD_ARR) {
                        uint8_t base_r = alloc_temp();
                        uint8_t bh = dst_hw(base_r, 0);
                        if (bh != ph) emit(OP_MOV_RR, bh, ph);
                        if (fld.slot_off) emit(OP_ADD_RI32, bh, static_cast<uint32_t>(fld.slot_off * 8));
                        uint8_t ih = as_hw(idx, 1);
                        emit(OP_ARR_GET, dh, bh, ih);
                    } else {
                        uint8_t ih = as_hw(idx, 1);
                        emit(OP_PTR_ARR_GET, dh, ph, fld.slot_off, ih);
                    }
                    commit_dst(dst, dh);
                    cur_v = apply_bias_add(Val{dst, false, 0, -1}, fld.bias, TY_INT);
                }
                cur_ident.clear();
            } else if (cur_v.cls_idx >= 0) {
                int fi = classes[cur_v.cls_idx].find_field(member);
                if (fi >= 0) {
                    const auto& fld = classes[cur_v.cls_idx].fields[fi];
                    uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                    uint8_t ph = as_hw(cur_v, 0);
                    uint8_t dh = dst_hw(dst, 0);
                    if (fld.kind == FLD_BIT) {
                        uint64_t mask = (fld.bit_cnt >= 64) ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
                        emit(OP_GET_BIT_CONST, dh, ph, fld.slot_off, fld.bit_pos, mask);
                    } else {
                        emit(OP_LOAD_PTR_OFF, dh, ph, fld.slot_off);
                    }
                    if (fld.val_type == TY_FLOAT) {
                        uint8_t dx = alloc_xtemp();
                        emit(OP_GP2X, dx, dh);
                        cur_v = Val{dx, false, 0, -1, TY_FLOAT, false, true};
                    } else {
                        commit_dst(dst, dh);
                        cur_v = apply_bias_add(Val{dst, false, 0, -1}, fld.bias, fld.val_type);
                    }
                } else {
                    uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                    uint8_t dh = dst_hw(dst, 0);
                    uint8_t ph = as_hw(cur_v, 1);
                    uint8_t ah = as_hw(Val{0, true, get_attr_id(member)}, 2);
                    emit(OP_CALL_I64_2, dh, ph, ah, reinterpret_cast<uint64_t>(&gsl_bridge_obj_get_dyn));
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, -1, TY_INT};
                }
                cur_ident.clear();
            } else {
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t ph = as_hw(cur_v, 1);
                uint8_t ah = as_hw(Val{0, true, get_attr_id(member)}, 2);
                emit(OP_CALL_I64_2, dh, ph, ah, reinterpret_cast<uint64_t>(&gsl_bridge_obj_get_dyn));
                commit_dst(dst, dh);
                cur_v = Val{dst, false, 0, -1, TY_INT};
                cur_ident.clear();
            }
        } else if (match(Tok::LBracket)) {
            if (!cur_ident.empty() && ctx().unrolled_dicts.count(cur_ident)) {
                size_t ki = cur;
                std::string kid; Val kv;
                parse_const_dict_key_at(ki, kid, kv);
                cur = ki;
                match(Tok::RBracket);
                const auto& ud = ctx().unrolled_dicts[cur_ident];
                auto it = ud.entries.find(kid);
                if (it == ud.entries.end() || !it->second.present) {
                    funcs[ctx().fn_id].warnings.push_back(
                        "[Geemeth Warning] KeyError: key '" + kid + "' not found in dict (defaulting to 0)");
                    cur_v = Val{0, true, 0, -1, TY_INT, true};
                } else {
                    const auto& ent = it->second;
                    cur_v = Val{ent.slot, false, 0, -1, ent.type,
                                (!ent.is_xmm && ctx().slot_u31[ent.slot]), ent.is_xmm};
                }
                cur_ident.clear();
                continue;
            }

            bool is_slice = false;
            Val st_val{0, true, 0}, en_val{0, true, INT64_MAX};
            if (match(Tok::Colon)) {
                is_slice = true;
                if (peek().type != Tok::RBracket) en_val = expr();
                match(Tok::RBracket);
            } else {
                st_val = expr();
                if (match(Tok::Colon)) {
                    is_slice = true;
                    if (peek().type != Tok::RBracket) en_val = expr();
                    match(Tok::RBracket);
                } else {
                    match(Tok::RBracket);
                }
            }

            if (is_slice) {
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t ah = as_hw(cur_v, 1);
                uint8_t bh = as_hw(st_val, 2);
                uint8_t ch = as_hw(en_val, 3);
                if (cur_v.type == TY_STR8) {
                    emit(OP_CALL_I64_3, dh, ah, bh, ch, reinterpret_cast<uint64_t>(&gsl_bridge_str8_slice));
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, -1, TY_STR8, false};
                } else if (cur_v.type == TY_STR) {
                    emit(OP_CALL_I64_3, dh, ah, bh, ch, reinterpret_cast<uint64_t>(&gsl_bridge_str_slice));
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, -1, TY_STR, false};
                } else {
                    emit(OP_CALL_I64_3, dh, ah, bh, ch, reinterpret_cast<uint64_t>(&gsl_bridge_list_slice));
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, -1, TY_LIST, false};
                }
                cur_ident.clear();
                continue;
            }

            Val idx = st_val;
            if (cur_v.type == TY_DICT) {
                if (idx.type == TY_FLOAT) idx = Val{0, true, static_cast<int64_t>(canonical_dict_key_bits(idx)), -1, TY_FLOAT};
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t mh = as_hw(cur_v, 1);
                uint8_t kh = as_hw(idx, 2);
                emit(OP_CALL_I64_2, dh, mh, kh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_get));
                ValType dvty = (!cur_ident.empty() && ctx().dict_val_types.count(cur_ident))
                               ? ctx().dict_val_types[cur_ident] : TY_INT;
                if (dvty == TY_FLOAT) {
                    uint8_t dx = alloc_xtemp();
                    emit(OP_GP2X, dx, dh);
                    cur_v = Val{dx, false, 0, -1, TY_FLOAT, false, true};
                } else {
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, -1, dvty, false};
                }
            } else if (cur_v.type == TY_STR8) {
                if (cur_v.is_const && idx.is_const) {
                    int64_t len = gsl_bridge_len_str8(static_cast<uint64_t>(cur_v.imm));
                    int64_t ii = (idx.imm < 0) ? (idx.imm + len) : idx.imm;
                    if (ii >= 0 && ii < len) {
                        uint64_t ch = (static_cast<uint64_t>(cur_v.imm) >> (ii * 8)) & 0xFFULL;
                        cur_v = Val{0, true, static_cast<int64_t>(ch), -1, TY_STR8, false};
                    } else {
                        funcs[ctx().fn_id].warnings.push_back(
                            "[Geemeth Warning] IndexError: string index " + std::to_string(idx.imm) +
                            " out of bounds (len=" + std::to_string(len) + ")");
                        cur_v = Val{0, true, 0, -1, TY_STR8, false};
                    }
                } else {
                    uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                    uint8_t sh = as_hw(cur_v, 1);
                    uint8_t ih = as_hw(idx, 2);
                    uint8_t dh = dst_hw(dst, 0);
                    emit(OP_CALL_I64_2, dh, sh, ih, reinterpret_cast<uint64_t>(&gsl_bridge_str8_at));
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, -1, TY_STR8, false};
                }
            } else if (cur_v.type == TY_STR) {
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t sh = as_hw(cur_v, 1);
                uint8_t ih = as_hw(idx, 2);
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_CALL_I64_2, dh, sh, ih, reinterpret_cast<uint64_t>(&gsl_bridge_str_at));
                commit_dst(dst, dh);
                cur_v = Val{dst, false, 0, -1, TY_STR8, false};
            } else {
                bool in_b = !cur_ident.empty() && is_proven_inbounds(idx, cur_ident);
                ValType ety = (!cur_ident.empty() && ctx().list_elem_types.count(cur_ident))
                              ? ctx().list_elem_types[cur_ident] : TY_INT;
                int ecls = (!cur_ident.empty() && ctx().list_elem_cls.count(cur_ident))
                           ? ctx().list_elem_cls[cur_ident] : -1;
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t ah = as_hw(cur_v, 0);
                uint8_t ih = as_hw(idx, 1);
                uint8_t dh = dst_hw(dst, 0);
                emit(in_b ? OP_ARR_GET : OP_ARR_GET_CHK, dh, ah, ih);
                if (ety == TY_FLOAT) {
                    uint8_t dx = alloc_xtemp();
                    emit(OP_GP2X, dx, dh);
                    cur_v = Val{dx, false, 0, -1, TY_FLOAT, false, true};
                } else {
                    commit_dst(dst, dh);
                    cur_v = Val{dst, false, 0, ecls, ety, false};
                }
            }
            cur_ident.clear();
        }
    }
    return cur_v;
}

inline Val Compiler::primary(int target_slot, bool target_is_xmm) {
    if (match(Tok::True))  return Val{0, true, 1, -1, TY_BOOL, true};
    if (match(Tok::False)) return Val{0, true, 0, -1, TY_BOOL, true};
    if (match(Tok::None))  return Val{0, true, 0, -1, TY_NONE, true};
    if (peek().type == Tok::IntLit) {
        int64_t v = advance().val;
        return Val{0, true, v, -1, TY_INT, (v >= 0 && v <= 0x7FFFFFFFLL)};
    }
    if (peek().type == Tok::FloatLit) return Val{0, true, advance().val, -1, TY_FLOAT, false, false};

    if (peek().type == Tok::StrLit) {
        std::string s = advance().text;
        if (s.size() <= 8) return Val{0, true, pack_str8(s), -1, TY_STR8, false};
        const char* sp = intern_str(s);
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        uint8_t ah = as_hw(Val{0, true, reinterpret_cast<int64_t>(sp)}, 1);
        uint8_t bh = as_hw(Val{0, true, static_cast<int64_t>(s.size())}, 2);
        emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&alloc_str_bytes));
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_STR, false};
    }

    if (match(Tok::Super)) {
        match(Tok::LParen); match(Tok::RParen);
        match(Tok::Dot);
        std::string mname = advance().text;
        match(Tok::LParen);
        std::vector<Val> args;
        while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
            args.push_back(expr());
            match(Tok::Comma);
        }
        match(Tok::RParen);
        int sc = ctx().self_cls;
        int pc = (sc >= 0) ? classes[sc].parent_cls : -1;
        if (pc >= 0) {
            int mi = classes[pc].find_method(mname);
            if (mi >= 0) {
                const auto& m = classes[pc].methods[mi];
                Val self_v{get_var("self"), false, 0, pc, TY_INT};
                std::vector<Val> full{self_v};
                full.insert(full.end(), args.begin(), args.end());
                return emit_call_to_fid(m.func_id, full, {}, target_slot, target_is_xmm, m.ret_cls, m.ret_type);
            }
        }
        return Val{0, true, 0, -1, TY_NONE, true};
    }

    if (match(Tok::LBrace)) {
        std::vector<std::pair<Val, Val>> items;
        bool has_str_ptr_key = false;
        while (peek().type != Tok::RBrace && peek().type != Tok::Eof) {
            Val k = expr();
            match(Tok::Colon);
            Val v = expr();
            if (k.type == TY_STR) has_str_ptr_key = true;
            if (k.type == TY_FLOAT) k = Val{0, true, static_cast<int64_t>(canonical_dict_key_bits(k)), -1, TY_FLOAT};
            items.push_back({k, v});
            match(Tok::Comma);
        }
        match(Tok::RBrace);
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        uint8_t kh_flag = as_hw(Val{0, true, has_str_ptr_key ? 1 : 0}, 1);
        emit(OP_CALL_I64_1, dh, kh_flag, reinterpret_cast<uint64_t>(&gsl_bridge_dict_alloc));
        commit_dst(dst, dh);
        for (const auto& [k, v] : items) {
            uint8_t tmp = alloc_temp();
            uint8_t th = dst_hw(tmp, 0);
            uint8_t mh = as_hw(Val{dst, false, 0}, 1);
            uint8_t kh = as_hw(k, 2);
            uint8_t vh = as_hw(v, 3);
            emit(OP_CALL_I64_3, th, mh, kh, vh, reinterpret_cast<uint64_t>(&gsl_bridge_dict_set));
        }
        return Val{dst, false, 0, -1, TY_DICT, false};
    }

    if (match(Tok::LBracket)) {
        // Detect list comprehension `[expr for var in iter (if cond)]` before evaluating `expr`
        size_t scan = cur;
        int bd = 1;
        size_t for_pos = 0;
        while (scan < toks.size() && bd > 0) {
            if (toks[scan].type == Tok::LBracket || toks[scan].type == Tok::LParen || toks[scan].type == Tok::LBrace) ++bd;
            else if (toks[scan].type == Tok::RBracket || toks[scan].type == Tok::RParen || toks[scan].type == Tok::RBrace) --bd;
            else if (bd == 1 && toks[scan].type == Tok::For && for_pos == 0) for_pos = scan;
            ++scan;
        }
        size_t rbracket_pos = (scan > 0) ? (scan - 1) : scan;

        if (for_pos > 0) {
            size_t expr_pos = cur;
            cur = for_pos + 1;
            std::string lvar = advance().text;
            match(Tok::In);

            uint8_t res_slot = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t res_dh = dst_hw(res_slot, 0);
            uint8_t zh0 = as_hw(Val{0, true, 0}, 1);
            uint8_t zh1 = as_hw(Val{0, true, 0}, 2);
            emit(OP_CALL_I64_2, res_dh, zh0, zh1, reinterpret_cast<uint64_t>(&gsl_bridge_alloc_list));
            commit_dst(res_slot, res_dh);

            bool had_var = ctx().var_defined.count(lvar) > 0;
            ValType prev_vty = ctx().var_types.count(lvar) ? ctx().var_types[lvar] : TY_INT;
            uint8_t r_var = get_var(lvar);
            ctx().var_defined.insert(lvar);

            if (match(Tok::Range)) {
                match(Tok::LParen);
                Val e1 = expr();
                Val start_val{0, true, 0, -1, TY_INT, true};
                Val stop_val;
                if (match(Tok::Comma)) { start_val = e1; stop_val = expr(); }
                else stop_val = e1;
                match(Tok::RParen);
                ctx().var_types[lvar] = TY_INT;

                bool has_if = match(Tok::If);
                size_t cond_pos = cur;

                store_val_to_slot(r_var, start_val);
                uint8_t stop_slot = alloc_hidden_slot();
                store_val_to_slot(stop_slot, stop_val);
                uint8_t vh_g = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh_g = as_hw(Val{stop_slot, false, 0}, 1);
                uint32_t entry_guard = emit(OP_CMP_JGE, vh_g, sh_g, 0);

                uint32_t loop_body = static_cast<uint32_t>(lines().size());
                uint32_t skip_jmp = 0;
                if (has_if) {
                    cur = cond_pos;
                    skip_jmp = compile_cond_jump(false, 0);
                }
                cur = expr_pos;
                Val ev = expr();
                uint8_t ah = as_hw(Val{res_slot, false, 0}, 1);
                uint8_t vh = as_hw(ev, 2);
                uint8_t tmp = alloc_temp();
                emit(OP_CALL_I64_2, dst_hw(tmp, 0), ah, vh, reinterpret_cast<uint64_t>(&gsl_bridge_list_append));
                if (has_if) patch_jump_target(skip_jmp, static_cast<uint32_t>(lines().size()));

                if (is_hw_slot(r_var)) emit(OP_ADD_RI8, slot_to_hw(r_var), 1);
                else emit(OP_ADD_MEM_I8, r_var, 1);
                uint8_t vh_b = as_hw(Val{r_var, false, 0}, 0);
                uint8_t sh_b = as_hw(Val{stop_slot, false, 0}, 1);
                emit(OP_CMP_JL, vh_b, sh_b, loop_body);
                patch_jump_target(entry_guard, static_cast<uint32_t>(lines().size()));
                free_hidden_slot(stop_slot);
            } else {
                Val iter_v = expr();
                ValType elem_ty = TY_INT;
                if (iter_v.type == TY_STR) {
                    uint8_t tmp = alloc_temp(); uint8_t dh = dst_hw(tmp, 0);
                    emit(OP_CALL_I64_1, dh, as_hw(iter_v, 1), reinterpret_cast<uint64_t>(&gsl_bridge_str_chars));
                    commit_dst(tmp, dh); iter_v = Val{tmp, false, 0, -1, TY_LIST}; elem_ty = TY_STR8;
                } else if (iter_v.type == TY_STR8) {
                    uint8_t tmp = alloc_temp(); uint8_t dh = dst_hw(tmp, 0);
                    emit(OP_CALL_I64_1, dh, as_hw(iter_v, 1), reinterpret_cast<uint64_t>(&gsl_bridge_str8_chars));
                    commit_dst(tmp, dh); iter_v = Val{tmp, false, 0, -1, TY_LIST}; elem_ty = TY_STR8;
                }
                ctx().var_types[lvar] = elem_ty;
                bool has_if = match(Tok::If);
                size_t cond_pos = cur;

                uint8_t arr_slot = alloc_hidden_slot();
                uint8_t idx_slot = alloc_hidden_slot();
                uint8_t len_slot = alloc_hidden_slot();
                store_val_to_slot(arr_slot, iter_v);
                store_val_to_slot(idx_slot, Val{0, true, 0});
                uint8_t lh_len = dst_hw(len_slot, 0);
                emit(OP_LEN_ARR, lh_len, as_hw(Val{arr_slot, false, 0}, 1));
                commit_dst(len_slot, lh_len);
                uint32_t entry_guard = emit(OP_CMP_JGE, as_hw(Val{idx_slot, false, 0}, 0), as_hw(Val{len_slot, false, 0}, 1), 0);

                uint32_t loop_body = static_cast<uint32_t>(lines().size());
                uint8_t vh_get = dst_hw(r_var, 0);
                emit(OP_ARR_GET, vh_get, as_hw(Val{arr_slot, false, 0}, 0), as_hw(Val{idx_slot, false, 0}, 1));
                commit_dst(r_var, vh_get);

                uint32_t skip_jmp = 0;
                if (has_if) {
                    cur = cond_pos;
                    skip_jmp = compile_cond_jump(false, 0);
                }
                cur = expr_pos;
                Val ev = expr();
                uint8_t tmp = alloc_temp();
                emit(OP_CALL_I64_2, dst_hw(tmp, 0), as_hw(Val{res_slot, false, 0}, 1), as_hw(ev, 2),
                     reinterpret_cast<uint64_t>(&gsl_bridge_list_append));
                if (has_if) patch_jump_target(skip_jmp, static_cast<uint32_t>(lines().size()));

                if (is_hw_slot(idx_slot)) emit(OP_ADD_RI8, slot_to_hw(idx_slot), 1);
                else emit(OP_ADD_MEM_I8, idx_slot, 1);
                emit(OP_CMP_JL, as_hw(Val{idx_slot, false, 0}, 0), as_hw(Val{len_slot, false, 0}, 1), loop_body);
                patch_jump_target(entry_guard, static_cast<uint32_t>(lines().size()));
                free_hidden_slot(len_slot);
                free_hidden_slot(idx_slot);
                free_hidden_slot(arr_slot);
            }

            if (!had_var) ctx().var_defined.erase(lvar);
            else ctx().var_types[lvar] = prev_vty;
            cur = rbracket_pos + 1;
            return Val{res_slot, false, 0, -1, TY_LIST, false};
        }

        std::vector<Val> elems;
        while (peek().type != Tok::RBracket && peek().type != Tok::Eof) {
            elems.push_back(expr());
            match(Tok::Comma);
        }
        match(Tok::RBracket);
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        if (match(Tok::Star) && elems.size() == 1) {
            Val count_v = unary();
            uint8_t ch = as_hw(count_v, 1);
            uint8_t vh = as_hw(elems[0], 2);
            emit(OP_CALL_I64_2, dh, ch, vh, reinterpret_cast<uint64_t>(&gsl_bridge_alloc_list));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_LIST, false};
        }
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
        return Val{dst, false, 0, -1, TY_LIST, false};
    }

    if (match(Tok::Len)) {
        match(Tok::LParen);
        if (peek().type == Tok::Ident && peek(1).type == Tok::RParen && ctx().unrolled_dicts.count(peek().text)) {
            std::string dname = advance().text;
            match(Tok::RParen);
            const auto& ud = ctx().unrolled_dicts[dname];
            if (ud.len_known) return Val{0, true, ud.const_len, -1, TY_INT, true};
        }
        last_expr_ident.clear();
        Val arg = expr();
        std::string arg_ident = last_expr_ident;
        match(Tok::RParen);
        if (arg.type == TY_DICT) {
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ah = as_hw(arg, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_dict_len));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, true};
        }
        if (arg.type == TY_STR8) {
            if (arg.is_const) {
                return Val{0, true, gsl_bridge_len_str8(static_cast<uint64_t>(arg.imm)), -1, TY_INT, true};
            }
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ah = as_hw(arg, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_len_str8));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, true};
        }
        last_len_ident = arg_ident;
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t ah = as_hw(arg, 1);
        uint8_t dh = dst_hw(dst, 0);
        emit(OP_LEN_ARR, dh, ah);
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_INT, true};
    }

    if (match(Tok::StrCast)) {
        match(Tok::LParen);
        if (peek().type == Tok::RParen) { match(Tok::RParen); return Val{0, true, 0, -1, TY_STR8, false}; }
        Val inner = expr();
        match(Tok::RParen);
        return promote_to_str(inner);
    }

    if (match(Tok::IntCast)) {
        match(Tok::LParen);
        if (peek().type == Tok::RParen) { match(Tok::RParen); return Val{0, true, 0, -1, TY_INT, true}; }
        if (match(Tok::Input)) {
            match(Tok::LParen);
            if (peek().type == Tok::StrLit) {
                const char* sp = intern_str(advance().text);
                emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
            }
            match(Tok::RParen);
            match(Tok::RParen);
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_input), dh);
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        Val inner = expr(target_is_xmm ? -1 : target_slot, false);
        match(Tok::RParen);
        if (inner.type == TY_STR) {
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ah = as_hw(inner, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_str_to_i64));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        if (inner.type == TY_STR8) {
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ah = as_hw(inner, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_1, dh, ah, reinterpret_cast<uint64_t>(&gsl_bridge_str8_to_i64));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        if (inner.type == TY_FLOAT) {
            if (inner.is_const) {
                int64_t iv = static_cast<int64_t>(std::bit_cast<double>(inner.imm));
                return Val{0, true, iv, -1, TY_INT, (iv >= 0 && iv <= 0x7FFFFFFFLL)};
            }
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ix = as_xmm(inner, 0);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_XF2I_R, dh, ix);
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_INT, false};
        }
        inner.type = TY_INT;
        return inner;
    }

    if (match(Tok::FloatCast)) {
        match(Tok::LParen);
        if (peek().type == Tok::RParen) { match(Tok::RParen); return Val{0, true, 0, -1, TY_FLOAT, false}; }
        if (match(Tok::Input)) {
            match(Tok::LParen);
            if (peek().type == Tok::StrLit) {
                const char* sp = intern_str(advance().text);
                emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
            }
            match(Tok::RParen);
            match(Tok::RParen);
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_input_f64), dh);
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }
        Val inner = expr(target_slot, target_is_xmm);
        match(Tok::RParen);
        if (inner.type == TY_STR || inner.type == TY_STR8) {
            uint8_t tmp = alloc_temp();
            uint8_t ah = as_hw(inner, 1);
            uint8_t dh = dst_hw(tmp, 0);
            uint64_t fn_addr = (inner.type == TY_STR)
                ? reinterpret_cast<uint64_t>(&gsl_bridge_str_to_f64)
                : reinterpret_cast<uint64_t>(&gsl_bridge_str8_to_f64);
            emit(OP_CALL_I64_1, dh, ah, fn_addr);
            uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, -1, TY_FLOAT, false, true};
        }
        return promote_to_float(inner);
    }

    if (match(Tok::Input)) {
        match(Tok::LParen);
        if (peek().type == Tok::StrLit) {
            const char* sp = intern_str(advance().text);
            emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
        }
        match(Tok::RParen);
        uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_input_str), dh);
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_STR, false};
    }

    if (peek().type == Tok::Ident) {
        std::string name = advance().text;

        if (imported_symbols.count(name)) {
            const auto& [midx, orig] = imported_symbols[name];
            const auto& mi = modules[midx];
            if (mi.is_native && !match(Tok::LParen)) {
                if (mi.name == "math") {
                    if (orig == "pi")  return Val{0, true, std::bit_cast<int64_t>(3.14159265358979323846), -1, TY_FLOAT};
                    if (orig == "e")   return Val{0, true, std::bit_cast<int64_t>(2.71828182845904523536), -1, TY_FLOAT};
                    if (orig == "tau") return Val{0, true, std::bit_cast<int64_t>(6.28318530717958647692), -1, TY_FLOAT};
                }
            }
            if (toks[cur - 1].type == Tok::LParen) {
                std::vector<Val> args;
                while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                    args.push_back(expr());
                    match(Tok::Comma);
                }
                match(Tok::RParen);
                return emit_native_module_call(mi.name, orig, args, target_slot, target_is_xmm);
            }
        }

        if (match(Tok::LParen)) {
            std::vector<Val> pos_args;
            std::vector<std::pair<std::string, Val>> kw_args;
            while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                if (peek().type == Tok::Ident && peek(1).type == Tok::Assign) {
                    std::string kn = advance().text; advance();
                    kw_args.push_back({kn, expr()});
                } else {
                    pos_args.push_back(expr());
                }
                match(Tok::Comma);
            }
            match(Tok::RParen);

            if (name == "sqrt" && pos_args.size() == 1) {
                Val fx = promote_to_float(pos_args[0]);
                if (fx.is_const) return Val{0, true, std::bit_cast<int64_t>(std::sqrt(std::bit_cast<double>(fx.imm))), -1, TY_FLOAT};
                uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                emit(OP_XSQRT_R, dx, as_xmm(fx, 0));
                return Val{dx, false, 0, -1, TY_FLOAT, false, true};
            }
            if (name == "pow" && pos_args.size() == 2) {
                Val fa = promote_to_float(pos_args[0]);
                Val fb = promote_to_float(pos_args[1]);
                if (fa.is_const && fb.is_const) {
                    return Val{0, true, std::bit_cast<int64_t>(std::pow(std::bit_cast<double>(fa.imm), std::bit_cast<double>(fb.imm))), -1, TY_FLOAT};
                }
                uint8_t tmp = alloc_temp();
                uint8_t dh = dst_hw(tmp, 0);
                emit(OP_CALL_I64_2, dh, as_hw(fa, 1), as_hw(fb, 2), reinterpret_cast<uint64_t>(&gsl_bridge_pow_f64));
                uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                emit(OP_GP2X, dx, dh);
                return Val{dx, false, 0, -1, TY_FLOAT, false, true};
            }
            if (name == "abs" && pos_args.size() == 1) {
                Val x = pos_args[0];
                if (x.type == TY_FLOAT) {
                    if (x.is_const) return Val{0, true, std::bit_cast<int64_t>(std::fabs(std::bit_cast<double>(x.imm))), -1, TY_FLOAT};
                    uint8_t tmp = alloc_temp(); uint8_t dh = dst_hw(tmp, 0);
                    emit(OP_CALL_I64_1, dh, as_hw(x, 1), reinterpret_cast<uint64_t>(&gsl_bridge_math_fabs));
                    uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                    emit(OP_GP2X, dx, dh);
                    return Val{dx, false, 0, -1, TY_FLOAT, false, true};
                }
                if (x.is_const) return Val{0, true, x.imm < 0 ? -x.imm : x.imm, -1, TY_INT, true};
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t xh = as_hw(x, 0);
                if (dh != xh) emit(OP_MOV_RR, dh, xh);
                uint32_t jge = emit(OP_CMP_RI_JGE, dh, 0, 0);
                emit(OP_NEG_R, dh, dh);
                patch_jump_target(jge, static_cast<uint32_t>(lines().size()));
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_INT, false};
            }
            if (name == "round" && !pos_args.empty()) {
                Val x = pos_args[0];
                if (x.type != TY_FLOAT) return x;
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_CALL_I64_1, dh, as_hw(x, 1), reinterpret_cast<uint64_t>(&gsl_bridge_f64_round));
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_INT, false};
            }
            if (name == "sum" && pos_args.size() == 1) {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_CALL_I64_1, dh, as_hw(pos_args[0], 1), reinterpret_cast<uint64_t>(&gsl_bridge_list_sum));
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_INT, false};
            }
            if ((name == "min" || name == "max") && !pos_args.empty()) {
                bool is_min = (name == "min");
                if (pos_args.size() == 1 && pos_args[0].type == TY_LIST) {
                    uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                    uint8_t dh = dst_hw(dst, 0);
                    emit(OP_CALL_I64_1, dh, as_hw(pos_args[0], 1),
                         reinterpret_cast<uint64_t>(is_min ? &gsl_bridge_list_min : &gsl_bridge_list_max));
                    commit_dst(dst, dh);
                    return Val{dst, false, 0, -1, TY_INT, false};
                }
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                store_val_to_slot(dst, pos_args[0]);
                for (size_t i = 1; i < pos_args.size(); ++i) {
                    uint8_t dh = as_hw(Val{dst, false, 0}, 0);
                    uint8_t ch = as_hw(pos_args[i], 1);
                    uint32_t skip = emit(is_min ? OP_CMP_JL : OP_CMP_JG, dh, ch, 0);
                    store_val_to_slot(dst, pos_args[i]);
                    patch_jump_target(skip, static_cast<uint32_t>(lines().size()));
                }
                return Val{dst, false, 0, -1, pos_args[0].type, false};
            }
            if (name == "ord" && pos_args.size() == 1) {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_CALL_I64_2, dh, as_hw(pos_args[0], 1),
                     as_hw(Val{0, true, pos_args[0].type == TY_STR ? 1 : 0}, 2),
                     reinterpret_cast<uint64_t>(&gsl_bridge_ord));
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_INT, true};
            }
            if (name == "chr" && pos_args.size() == 1) {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_CALL_I64_1, dh, as_hw(pos_args[0], 1), reinterpret_cast<uint64_t>(&gsl_bridge_chr));
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_STR8, false};
            }
            if (name == "bool" && pos_args.size() == 1) {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                uint8_t ih = as_hw(pos_args[0], 1);
                emit(OP_NOT_R, dh, ih);
                emit(OP_NOT_R, dh, dh);
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_BOOL, true};
            }
            if (name == "list") {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                if (pos_args.empty()) {
                    emit(OP_CALL_I64_2, dh, as_hw(Val{0, true, 0}, 1), as_hw(Val{0, true, 0}, 2),
                         reinterpret_cast<uint64_t>(&gsl_bridge_alloc_list));
                    commit_dst(dst, dh);
                    return Val{dst, false, 0, -1, TY_LIST, false};
                }
                if (pos_args[0].type == TY_STR) {
                    emit(OP_CALL_I64_1, dh, as_hw(pos_args[0], 1), reinterpret_cast<uint64_t>(&gsl_bridge_str_chars));
                    commit_dst(dst, dh);
                    return Val{dst, false, 0, -1, TY_LIST, false};
                }
                if (pos_args[0].type == TY_STR8) {
                    emit(OP_CALL_I64_1, dh, as_hw(pos_args[0], 1), reinterpret_cast<uint64_t>(&gsl_bridge_str8_chars));
                    commit_dst(dst, dh);
                    return Val{dst, false, 0, -1, TY_LIST, false};
                }
                return pos_args[0];
            }
            if (name == "dict") {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_CALL_I64_1, dh, as_hw(Val{0, true, 0}, 1), reinterpret_cast<uint64_t>(&gsl_bridge_dict_alloc));
                commit_dst(dst, dh);
                return Val{dst, false, 0, -1, TY_DICT, false};
            }

            int ci = find_class(name);
            if (ci >= 0) {
                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                if (classes[ci].is_struct) {
                    uint8_t obj_base = ctx().next_obj_slot;
                    uint8_t slots_needed = std::max<uint8_t>(1, classes[ci].total_slots);
                    ctx().next_obj_slot += slots_needed;
                    emit(OP_LEA_FRAME, dh, obj_base);
                } else {
                    uint8_t sh = as_hw(Val{0, true, std::max<uint8_t>(1, classes[ci].total_slots)}, 1);
                    emit(OP_CALL_I64_1, dh, sh, reinterpret_cast<uint64_t>(&gsl_bridge_alloc_obj));
                }
                commit_dst(dst, dh);

                int init_m = classes[ci].find_method("__init__");
                if (init_m >= 0 && engine_ptr) {
                    std::vector<Val> full{Val{dst, false, 0, ci}};
                    full.insert(full.end(), pos_args.begin(), pos_args.end());
                    emit_call_to_fid(classes[ci].methods[init_m].func_id, full, kw_args, -1, false, -1, TY_NONE);
                }
                return Val{dst, false, 0, ci, TY_INT, false};
            }

            auto it = func_ids.find(name);
            if (it != func_ids.end()) {
                int rcls = func_ret_cls.count(name) ? func_ret_cls[name] : -1;
                ValType rty = func_ret_type.count(name) ? func_ret_type[name] : TY_INT;
                return emit_call_to_fid(it->second, pos_args, kw_args, target_slot, target_is_xmm, rcls, rty);
            }
            funcs[ctx().fn_id].warnings.push_back(
                "[Geemeth Warning] NameError: function '" + name + "' is not defined");
            return Val{0, true, 0, -1, TY_INT, true};
        }

        last_expr_ident = name;
        if (!ctx().var_defined.count(name)) {
            warn_undefined_var(name);
            return Val{0, true, 0, -1, TY_INT, true};
        }
        ValType vty = ctx().var_types.count(name) ? ctx().var_types[name] : TY_INT;
        if (vty == TY_FLOAT) {
            auto [xs, is_xr] = get_xmm_var(name);
            return Val{xs, false, 0, -1, TY_FLOAT, false, is_xr};
        }
        uint8_t vs = get_var(name);
        int vcls = ctx().var_cls.count(name) ? ctx().var_cls[name] : -1;
        return Val{vs, false, 0, vcls, vty, ctx().slot_u31[vs], false};
    }

    if (match(Tok::LParen)) {
        Val r = expr(target_slot, target_is_xmm);
        match(Tok::RParen);
        return r;
    }
    advance();
    return Val{0, true, 0, -1, TY_INT, true};
}

} // namespace Geemeth