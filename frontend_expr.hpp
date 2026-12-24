#pragma once
#include "frontend_compiler.hpp"

namespace Geemeth {

inline Val Compiler::expr(int target_slot, bool target_is_xmm) {
    return logic_or(target_slot, target_is_xmm);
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
            return Val{0, true, is_zero ? 1 : 0, -1, TY_INT, true};
        }
        uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
        uint8_t ih = as_hw(inner, 1);
        uint8_t dh = dst_hw(dst, 0);
        emit(OP_NOT_R, dh, ih);
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_INT, true};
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
            return Val{0, true, found ? 1 : 0, -1, TY_INT, true};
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
        return Val{dst, false, 0, -1, TY_INT, true};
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
            return Val{dst, false, 0, -1, TY_INT, true};
        }

        if (lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) {
            if (lhs.is_const && rhs.is_const) {
                double a = (lhs.type == TY_FLOAT) ? std::bit_cast<double>(lhs.imm) : static_cast<double>(lhs.imm);
                double b = (rhs.type == TY_FLOAT) ? std::bit_cast<double>(rhs.imm) : static_cast<double>(rhs.imm);
                bool r = (op == Tok::Eq) ? (a == b) : (op == Tok::Ne) ? (a != b) :
                         (op == Tok::Lt) ? (a < b)  : (op == Tok::Le) ? (a <= b) :
                         (op == Tok::Gt) ? (a > b)  : (a >= b);
                return Val{0, true, r ? 1 : 0, -1, TY_INT, true};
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
            return Val{dst, false, 0, -1, TY_INT, true};
        }

        if (lhs.is_const && rhs.is_const) {
            bool r = (op == Tok::Eq) ? (lhs.imm == rhs.imm) : (op == Tok::Ne) ? (lhs.imm != rhs.imm) :
                     (op == Tok::Lt) ? (lhs.imm < rhs.imm)  : (op == Tok::Le) ? (lhs.imm <= rhs.imm) :
                     (op == Tok::Gt) ? (lhs.imm > rhs.imm)  : (lhs.imm >= rhs.imm);
            return Val{0, true, r ? 1 : 0, -1, TY_INT, true};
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
        return Val{dst, false, 0, -1, TY_INT, true};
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
    bool has_op = (peek(1).type == Tok::Star || peek(1).type == Tok::Slash || peek(1).type == Tok::Percent);
    Val lhs = unary(has_op ? -1 : target_slot, has_op ? false : target_is_xmm);
    while (peek().type == Tok::Star || peek().type == Tok::Slash || peek().type == Tok::Percent) {
        Tok op = advance().type;
        Val rhs = unary(-1, false);
        bool more = (peek().type == Tok::Star || peek().type == Tok::Slash || peek().type == Tok::Percent);

        if ((lhs.type == TY_FLOAT || rhs.type == TY_FLOAT) && (op == Tok::Star || op == Tok::Slash)) {
            if (lhs.is_const && rhs.is_const) {
                double a = (lhs.type == TY_FLOAT) ? std::bit_cast<double>(lhs.imm) : static_cast<double>(lhs.imm);
                double b = (rhs.type == TY_FLOAT) ? std::bit_cast<double>(rhs.imm) : static_cast<double>(rhs.imm);
                double r = (op == Tok::Star) ? (a * b) : (a / b);
                lhs = Val{0, true, std::bit_cast<int64_t>(r), -1, TY_FLOAT, false, false};
                continue;
            }
            uint8_t dx = (!more && target_is_xmm && target_slot >= 3 && target_slot <= 15)
                         ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
            uint8_t lx = as_xmm(lhs, 0);
            uint8_t rx = as_xmm(rhs, 1);
            uint8_t xop = (op == Tok::Star) ? OP_XMUL_RR : OP_XDIV_RR;
            if (dx == lx) emit(xop, dx, rx);
            else if (dx == rx && op == Tok::Star) emit(OP_XMUL_RR, dx, lx);
            else if (dx == rx) { emit(OP_XMOV_RR, 2, lx); emit(OP_XDIV_RR, 2, rx); emit(OP_XMOV_RR, dx, 2); }
            else { emit(OP_XMOV_RR, dx, lx); emit(xop, dx, rx); }
            lhs = Val{dx, false, 0, -1, TY_FLOAT, false, true};
            continue;
        }

        if (lhs.is_const && rhs.is_const && (op == Tok::Star || rhs.imm != 0)) {
            int64_t r = op == Tok::Star ? (lhs.imm * rhs.imm) : (op == Tok::Slash ? lhs.imm / rhs.imm : lhs.imm % rhs.imm);
            lhs = Val{0, true, r, -1, TY_INT, (r >= 0 && r <= 0x7FFFFFFFLL)};
            continue;
        }
        if (rhs.is_const && rhs.imm == 1 && (op == Tok::Slash || op == Tok::Percent)) {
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
                    emit(op == Tok::Slash ? OP_DIV_CONST_U32_FAST : OP_MOD_CONST_U32_FAST, dh, lh, C, M32, k);
                    commit_dst(dst, dh);
                }
            } else {
                if (op == Tok::Percent && dh == lh && is_hw_slot(dst)) {
                    emit(OP_MOD_CONST_INPLACE, lh, C, M32, k);
                } else {
                    emit(op == Tok::Slash ? OP_DIV_CONST_U32 : OP_MOD_CONST_U32, dh, lh, C, M32, k);
                    commit_dst(dst, dh);
                }
            }
        } else {
            uint8_t lh = as_hw(lhs, 0);
            uint8_t rh = as_hw(rhs, 1);
            uint8_t dh = dst_hw(dst, 1);
            emit(op == Tok::Slash ? OP_DIV_RR : OP_MOD_RR, dh, lh, rh);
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

inline Val Compiler::emit_method_call(Val obj, const std::string& mname, int target_slot) {
    std::vector<Val> args;
    while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
        args.push_back(expr());
        match(Tok::Comma);
    }
    match(Tok::RParen);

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
        return Val{0, true, 0};
    }

    if (obj.cls_idx < 0) return Val{0, true, 0};
    int mi = classes[obj.cls_idx].find_method(mname);
    if (mi < 0) return Val{0, true, 0};
    const auto& m = classes[obj.cls_idx].methods[mi];

    static constexpr uint64_t FRAME_ADV = 192;
    uint8_t oh = as_hw(obj, 0);
    emit(OP_STORE_MEM, FRAME_ADV, oh);
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i].type == TY_FLOAT) {
            uint8_t ax = as_xmm(args[i], 0);
            emit(OP_XSTORE_MEM, FRAME_ADV + 1 + i, ax);
        } else {
            uint8_t ah = as_hw(args[i], 0);
            emit(OP_STORE_MEM, FRAME_ADV + 1 + i, ah);
        }
    }

    uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
    if (engine_ptr) {
        uint8_t dh = dst_hw(dst, 0);
        uint64_t fn_slot_addr = engine_ptr->ensure_fn_slot(m.func_id);
        emit(OP_CALL, FRAME_ADV, fn_slot_addr, dh);
        if (m.ret_type == TY_FLOAT) {
            uint8_t dx = alloc_xtemp();
            emit(OP_GP2X, dx, dh);
            return Val{dx, false, 0, m.ret_cls, TY_FLOAT, false, true};
        }
        commit_dst(dst, dh);
    }
    return Val{dst, false, 0, m.ret_cls, m.ret_type, false};
}

inline Val Compiler::postfix(int target_slot) {
    last_expr_ident.clear();
    Val cur_v = primary(target_slot, false);
    std::string cur_ident = last_expr_ident;

    while (peek().type == Tok::Dot || peek().type == Tok::LBracket) {
        if (match(Tok::Dot)) {
            cur_ident.clear();
            std::string member = advance().text;
            if (match(Tok::LParen)) {
                cur_v = emit_method_call(cur_v, member, target_slot);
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
                }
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
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t ah = as_hw(cur_v, 0);
                uint8_t ih = as_hw(idx, 1);
                uint8_t dh = dst_hw(dst, 0);
                emit(in_b ? OP_ARR_GET : OP_ARR_GET_CHK, dh, ah, ih);
                commit_dst(dst, dh);
                cur_v = Val{dst, false, 0, -1, TY_INT, false};
            }
            cur_ident.clear();
        }
    }
    return cur_v;
}

inline Val Compiler::primary(int target_slot, bool target_is_xmm) {
    if (match(Tok::True))  return Val{0, true, 1, -1, TY_INT, true};
    if (match(Tok::False)) return Val{0, true, 0, -1, TY_INT, true};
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
        Val inner = expr();
        match(Tok::RParen);
        return promote_to_str(inner);
    }

    if (match(Tok::IntCast)) {
        match(Tok::LParen);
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
        if (match(Tok::LParen)) {
            std::vector<Val> args;
            while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                args.push_back(expr());
                match(Tok::Comma);
            }
            match(Tok::RParen);

            if (name == "sqrt" && args.size() == 1) {
                Val fx = promote_to_float(args[0]);
                if (fx.is_const) {
                    double r = std::sqrt(std::bit_cast<double>(fx.imm));
                    return Val{0, true, std::bit_cast<int64_t>(r), -1, TY_FLOAT, false, false};
                }
                uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                uint8_t ax = as_xmm(fx, 0);
                emit(OP_XSQRT_R, dx, ax);
                return Val{dx, false, 0, -1, TY_FLOAT, false, true};
            }

            if (name == "pow" && args.size() == 2) {
                Val fa = promote_to_float(args[0]);
                Val fb = promote_to_float(args[1]);
                if (fa.is_const && fb.is_const) {
                    double r = std::pow(std::bit_cast<double>(fa.imm), std::bit_cast<double>(fb.imm));
                    return Val{0, true, std::bit_cast<int64_t>(r), -1, TY_FLOAT, false, false};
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

            int ci = find_class(name);
            if (ci >= 0) {
                uint8_t obj_base = ctx().next_obj_slot;
                uint8_t slots_needed = std::max<uint8_t>(1, classes[ci].total_slots);
                ctx().next_obj_slot += slots_needed;

                uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_LEA_FRAME, dh, obj_base);
                commit_dst(dst, dh);

                int init_m = classes[ci].find_method("__init__");
                if (init_m >= 0 && engine_ptr) {
                    static constexpr uint64_t FRAME_ADV = 192;
                    uint8_t oh = as_hw(Val{dst, false, 0, ci}, 0);
                    emit(OP_STORE_MEM, FRAME_ADV, oh);
                    for (size_t i = 0; i < args.size(); ++i) {
                        if (args[i].type == TY_FLOAT) {
                            uint8_t ax = as_xmm(args[i], 0);
                            emit(OP_XSTORE_MEM, FRAME_ADV + 1 + i, ax);
                        } else {
                            uint8_t ah = as_hw(args[i], 0);
                            emit(OP_STORE_MEM, FRAME_ADV + 1 + i, ah);
                        }
                    }
                    uint8_t dummy = alloc_temp();
                    uint8_t dmy_hw = dst_hw(dummy, 0);
                    uint64_t fn_slot_addr = engine_ptr->ensure_fn_slot(classes[ci].methods[init_m].func_id);
                    emit(OP_CALL, FRAME_ADV, fn_slot_addr, dmy_hw);
                }
                return Val{dst, false, 0, ci, TY_INT, false};
            }

            static constexpr uint64_t FRAME_ADV = 192;
            for (size_t i = 0; i < args.size(); ++i) {
                if (args[i].type == TY_FLOAT) {
                    uint8_t ax = as_xmm(args[i], 0);
                    emit(OP_XSTORE_MEM, FRAME_ADV + i, ax);
                } else {
                    uint8_t ah = as_hw(args[i], 0);
                    emit(OP_STORE_MEM, FRAME_ADV + i, ah);
                }
            }
            uint8_t dst = (!target_is_xmm && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            auto it = func_ids.find(name);
            int rcls = func_ret_cls.count(name) ? func_ret_cls[name] : -1;
            ValType rty = func_ret_type.count(name) ? func_ret_type[name] : TY_INT;
            if (it != func_ids.end() && engine_ptr) {
                uint8_t dh = dst_hw(dst, 0);
                uint64_t fn_slot_addr = engine_ptr->ensure_fn_slot(it->second);
                emit(OP_CALL, FRAME_ADV, fn_slot_addr, dh);
                if (rty == TY_FLOAT) {
                    uint8_t dx = (target_is_xmm && target_slot >= 3 && target_slot <= 15) ? static_cast<uint8_t>(target_slot) : alloc_xtemp();
                    emit(OP_GP2X, dx, dh);
                    return Val{dx, false, 0, rcls, TY_FLOAT, false, true};
                }
                commit_dst(dst, dh);
            } else {
                funcs[ctx().fn_id].warnings.push_back(
                    "[Geemeth Warning] NameError: function '" + name + "' is not defined");
                return Val{0, true, 0, -1, TY_INT, true};
            }
            return Val{dst, false, 0, rcls, rty, false};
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