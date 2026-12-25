#pragma once
#include "str.hpp"
#include "list.hpp"
#include "dict.hpp"
#include "oop.hpp"
#include <cmath>

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_input() noexcept { int64_t v = reader().read_int64(); g_compute_start_ns = now_ns(); return v; }
inline int64_t gsl_bridge_input_f64() noexcept { double v = reader().read_f64(); g_compute_start_ns = now_ns(); return std::bit_cast<int64_t>(v); }
inline int64_t gsl_bridge_input_str() noexcept { std::string s = reader().read_line(); g_compute_start_ns = now_ns(); return alloc_str_bytes(s.data(), static_cast<int64_t>(s.size())); }
inline void gsl_bridge_print_i64(int64_t v) noexcept { writer().write_i64(v); }
inline void gsl_bridge_print_f64(int64_t b) noexcept { writer().write_f64(std::bit_cast<double>(b)); }
inline void gsl_bridge_print_bool(int64_t v) noexcept { writer().write_str(v ? "True" : "False"); }
inline void gsl_bridge_print_none() noexcept { writer().write_str("None"); }
inline void gsl_bridge_print_sp() noexcept { writer().put_char(' '); }
inline void gsl_bridge_print_nl() noexcept { writer().put_nl(); writer().flush(); }

inline int64_t gsl_bridge_ipow(int64_t b, int64_t e) noexcept {
    if (e < 0) return 0; int64_t r = 1;
    while (e > 0) { if (e & 1) r *= b; e >>= 1; if (e > 0) b *= b; } return r;
}
inline int64_t gsl_bridge_ipow_mod(int64_t base, int64_t exp, int64_t mod) noexcept {
    if (mod == 0) return gsl_bridge_div0(); if (exp < 0 || mod == 1) return 0;
    uint64_t m = static_cast<uint64_t>(mod > 0 ? mod : -mod);
    uint64_t b = static_cast<uint64_t>((base % mod + mod) % mod), e = static_cast<uint64_t>(exp), r = 1;
    auto mm = [m](uint64_t a, uint64_t c) noexcept -> uint64_t {
#if defined(__SIZEOF_INT128__) && !defined(__INTELLISENSE__)
        return static_cast<uint64_t>((static_cast<unsigned __int128>(a) * c) % m);
#else
        uint64_t res = 0; a %= m;
        while (c > 0) { if (c & 1) res = (res + a) % m; a = (a << 1) % m; c >>= 1; } return res;
#endif
    };
    while (e > 0) { if (e & 1) r = mm(r, b); e >>= 1; if (e > 0) b = mm(b, b); }
    return static_cast<int64_t>(r);
}
inline int64_t gsl_bridge_pow_f64(int64_t a, int64_t b) noexcept { return std::bit_cast<int64_t>(std::pow(std::bit_cast<double>(a), std::bit_cast<double>(b))); }
inline int64_t gsl_bridge_f64_round(int64_t b) noexcept { return static_cast<int64_t>(std::llround(std::bit_cast<double>(b))); }
inline int64_t gsl_bridge_builtin_fabs(int64_t b) noexcept { return std::bit_cast<int64_t>(std::fabs(std::bit_cast<double>(b))); }
inline int64_t gsl_bridge_py_floordiv(int64_t a, int64_t b) noexcept {
    if (GSL_UNLIKELY(b == 0)) return gsl_bridge_div0();
    int64_t q = a / b, r = a % b; if (r != 0 && ((r ^ b) < 0)) --q; return q;
}
inline int64_t gsl_bridge_py_mod(int64_t a, int64_t b) noexcept {
    if (GSL_UNLIKELY(b == 0)) return gsl_bridge_div0();
    int64_t r = a % b; if (r != 0 && ((r ^ b) < 0)) r += b; return r;
}
inline int64_t gsl_bridge_i64_to_base(int64_t v, int64_t base) noexcept {
    char buf[72]; char* p = buf; uint64_t uv = (v < 0) ? (*p++ = '-', static_cast<uint64_t>(-v)) : static_cast<uint64_t>(v);
    *p++ = '0'; *p++ = (base == 16) ? 'x' : 'b';
    auto [ep, _] = std::to_chars(p, buf + sizeof(buf), uv, static_cast<int>(base));
    return alloc_str_bytes(buf, ep - buf);
}
} // extern "C"

namespace BuiltinsFeature {

inline void compile_print(IrEmitter& E) {
    auto& S = E.S; S.match(Tok::LParen); bool first = true; std::string end_s = "\n";
    while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) {
        if (S.peek().type == Tok::Ident && S.peek().text == "end" && S.peek(1).type == Tok::Assign) {
            S.advance(); S.advance();
            if (S.peek().type == Tok::StrLit) end_s = std::string(S.advance().text); else S.cb_expr(S, -1, false);
            S.match(Tok::Comma); continue;
        }
        if (!first) E.call_v0(&gsl_bridge_print_sp);
        first = false;
        if (S.peek().type == Tok::StrLit && (S.peek(1).type == Tok::Comma || S.peek(1).type == Tok::RParen)) {
            std::string_view s = S.advance().text;
            if (s.size() <= 8) { E.emit_imm(0, IrEmitter::pack_str8(s)); E.emit(OP_PRINT_I64, 0, reinterpret_cast<uint64_t>(&gsl_bridge_print_str8)); }
            else E.emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(E.intern_str(s)), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
        } else {
            Val v = S.cb_expr(S, -1, false);
            if (v.cls_idx >= 0) {
                int mi = S.classes[v.cls_idx].find_method("__str__"); if (mi < 0) mi = S.classes[v.cls_idx].find_method("__repr__");
                if (mi >= 0) { const auto& m = S.classes[v.cls_idx].methods[mi]; v = S.cb_call_fid(S, m.func_id, {v}, {}, -1, false, m.ret_cls, m.ret_type); }
            }
            if (v.type == TY_FLOAT) { E.emit(OP_X2GP, 0, E.as_xmm(v, 0)); E.emit(OP_PRINT_I64, 0, reinterpret_cast<uint64_t>(&gsl_bridge_print_f64)); }
            else if (v.type == TY_NONE) E.call_v0(&gsl_bridge_print_none);
            else {
                auto fp = (v.type==TY_BOOL) ? &gsl_bridge_print_bool : (v.type==TY_STR8) ? reinterpret_cast<void(*)(int64_t)>(&gsl_bridge_print_str8) :
                          (v.type==TY_STR) ? &gsl_bridge_print_str_arr : (v.type==TY_LIST) ? &gsl_bridge_print_list :
                          (v.type==TY_DICT) ? &gsl_bridge_print_dict : &gsl_bridge_print_i64;
                E.call_v1(fp, v);
            }
        }
        S.match(Tok::Comma);
    }
    S.match(Tok::RParen);
    if (end_s == "\n") E.call_v0(&gsl_bridge_print_nl);
    else if (!end_s.empty()) E.emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(E.intern_str(end_s)), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
}

inline void emit_prompt(IrEmitter& E) {
    if (E.S.peek().type == Tok::StrLit) {
        E.emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(E.intern_str(E.S.advance().text)), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
    }
}

inline Val compile_len(IrEmitter& E, int ts = -1) {
    auto& S = E.S; S.match(Tok::LParen);
    if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::RParen && S.ctx().unrolled_dicts.count(S.peek().text)) {
        std::string_view dn = S.advance().text; S.match(Tok::RParen);
        const auto& ud = S.ctx().unrolled_dicts.at(dn);
        if (ud.len_known) return Val{0, true, ud.const_len, -1, TY_INT, true};
    }
    S.last_expr_ident.clear(); Val arg = S.cb_expr(S, -1, false); std::string ai = S.last_expr_ident; S.match(Tok::RParen);
    if (arg.cls_idx >= 0) if (int mi = S.classes[arg.cls_idx].find_method("__len__"); mi >= 0)
        return S.cb_call_fid(S, S.classes[arg.cls_idx].methods[mi].func_id, {arg}, {}, ts, false, -1, TY_INT);
    if (arg.type == TY_DICT) return E.call_c1(&gsl_bridge_dict_len, arg, TY_INT, ts, true);
    if (arg.type == TY_STR || arg.type == TY_STR8) return StrFeature::len(E, arg, ts);
    S.last_len_ident = ai;
    uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
    E.emit(OP_LEN_ARR, dh, E.as_hw(arg, 1)); E.commit_dst(dst, dh);
    return Val{dst, false, 0, -1, TY_INT, true};
}

inline Val compile_int_cast(IrEmitter& E, int ts = -1) {
    auto& S = E.S; S.match(Tok::LParen);
    if (S.match(Tok::RParen)) return Val{0, true, 0, -1, TY_INT, true};
    if (S.match(Tok::Input)) { S.match(Tok::LParen); emit_prompt(E); S.match(Tok::RParen); S.match(Tok::RParen); return E.call_c0(&gsl_bridge_input, TY_INT, ts); }
    Val in = S.cb_expr(S, ts, false); S.match(Tok::RParen);
    if (in.type == TY_STR)  return E.call_c1(&gsl_bridge_str_to_i64, in, TY_INT, ts);
    if (in.type == TY_STR8) return E.call_c1(&gsl_bridge_str8_to_i64, in, TY_INT, ts);
    if (in.type == TY_FLOAT) {
        if (in.is_const) { int64_t iv = static_cast<int64_t>(std::bit_cast<double>(in.imm)); return Val{0, true, iv, -1, TY_INT, iv >= 0 && iv <= 0x7FFFFFFFLL}; }
        uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
        E.emit(OP_XF2I_R, dh, E.as_xmm(in, 0)); E.commit_dst(dst, dh); return Val{dst, false, 0, -1, TY_INT};
    }
    in.type = TY_INT; return in;
}

inline Val compile_float_cast(IrEmitter& E, int ts = -1, bool tx = false) {
    auto& S = E.S; S.match(Tok::LParen);
    if (S.match(Tok::RParen)) return Val{0, true, 0, -1, TY_FLOAT};
    if (S.match(Tok::Input)) { S.match(Tok::LParen); emit_prompt(E); S.match(Tok::RParen); S.match(Tok::RParen); return E.call_f0(&gsl_bridge_input_f64, ts, tx); }
    Val in = S.cb_expr(S, ts, tx); S.match(Tok::RParen);
    if (in.type == TY_STR || in.type == TY_STR8) return E.call_f1(in.type == TY_STR ? reinterpret_cast<int64_t(*)(int64_t)>(&gsl_bridge_str_to_f64) : reinterpret_cast<int64_t(*)(int64_t)>(&gsl_bridge_str8_to_f64), in, ts, tx);
    return E.promote_float(in);
}

inline bool try_call(IrEmitter& E, std::string_view name, const std::vector<Val>& a, int ts, bool tx, Val& out) {
    if (name == "sqrt" && a.size() == 1) {
        Val fx = E.promote_float(a[0]);
        if (fx.is_const) { out = Val{0, true, std::bit_cast<int64_t>(std::sqrt(std::bit_cast<double>(fx.imm))), -1, TY_FLOAT}; return true; }
        uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp();
        E.emit(OP_XSQRT_R, dx, E.as_xmm(fx, 0)); out = Val{dx, false, 0, -1, TY_FLOAT, false, true}; return true;
    }
    if (name == "pow" && a.size() == 3) { out = E.call_c3(&gsl_bridge_ipow_mod, a[0], a[1], a[2], TY_INT, ts); return true; }
    if (name == "pow" && a.size() == 2) {
        Val fa = E.promote_float(a[0]), fb = E.promote_float(a[1]);
        if (fa.is_const && fb.is_const) { out = Val{0, true, std::bit_cast<int64_t>(std::pow(std::bit_cast<double>(fa.imm), std::bit_cast<double>(fb.imm))), -1, TY_FLOAT}; return true; }
        out = E.call_f2(&gsl_bridge_pow_f64, fa, fb, ts, tx); return true;
    }
    if (name == "abs" && a.size() == 1) {
        if (OopFeature::try_unary(E, a[0], "__abs__", ts, tx, out)) return true;
        if (a[0].type == TY_FLOAT) {
            out = a[0].is_const ? Val{0, true, std::bit_cast<int64_t>(std::fabs(std::bit_cast<double>(a[0].imm))), -1, TY_FLOAT}
                                : E.call_f1(&gsl_bridge_builtin_fabs, a[0], ts, tx);
            return true;
        }
        if (a[0].is_const) { out = Val{0, true, a[0].imm < 0 ? -a[0].imm : a[0].imm, -1, TY_INT, true}; return true; }
        uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0), xh = E.as_hw(a[0], 0);
        if (dh != xh) E.emit(OP_MOV_RR, dh, xh);
        uint32_t jge = E.emit(OP_CMP_RI_JGE, dh, 0, 0); E.emit(OP_NEG_R, dh, dh); E.patch_jmp(jge, static_cast<uint32_t>(E.S.lines().size()));
        E.commit_dst(dst, dh); out = Val{dst, false, 0, -1, TY_INT}; return true;
    }
    if (name == "round" && !a.empty()) { out = (a[0].type == TY_FLOAT) ? E.call_c1(&gsl_bridge_f64_round, a[0], TY_INT, ts) : a[0]; return true; }
    if (name == "sum" && a.size() == 1) { out = E.call_c1(&gsl_bridge_list_sum, a[0], TY_INT, ts); return true; }
    if ((name == "min" || name == "max") && !a.empty()) {
        bool mn = (name == "min");
        if (a.size() == 1 && a[0].type == TY_LIST) { out = E.call_c1(mn ? &gsl_bridge_list_min : &gsl_bridge_list_max, a[0], TY_INT, ts); return true; }
        uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(); E.store_val(dst, a[0]);
        for (size_t i = 1; i < a.size(); ++i) {
            uint32_t sk = E.emit(mn ? OP_CMP_JL : OP_CMP_JG, E.as_hw(Val{dst, false, 0}, 0), E.as_hw(a[i], 1), 0);
            E.store_val(dst, a[i]); E.patch_jmp(sk, static_cast<uint32_t>(E.S.lines().size()));
        }
        out = Val{dst, false, 0, -1, a[0].type}; return true;
    }
    if ((name == "any" || name == "all") && a.size() == 1) { out = E.call_c1(name == "any" ? &gsl_bridge_list_any : &gsl_bridge_list_all, a[0], TY_BOOL, ts, true); return true; }
    if (name == "sorted" && !a.empty()) { out = E.call_c2(&gsl_bridge_list_sorted, a[0], a.size() >= 2 ? a[1] : Val{0, true, 0}, TY_LIST, ts); return true; }
    if ((name == "hex" || name == "bin") && a.size() == 1) { out = E.call_c2(&gsl_bridge_i64_to_base, a[0], Val{0, true, name == "hex" ? 16 : 2}, TY_STR, ts); return true; }
    if (name == "id" && a.size() == 1) { out = a[0]; out.type = TY_INT; out.cls_idx = -1; return true; }
    if (name == "ord" && a.size() == 1) { out = E.call_c2(&gsl_bridge_ord, a[0], Val{0, true, a[0].type == TY_STR ? 1 : 0}, TY_INT, ts, true); return true; }
    if (name == "chr" && a.size() == 1) { out = E.call_c1(&gsl_bridge_chr, a[0], TY_STR8, ts); return true; }
    if (name == "bool" && a.size() == 1) {
        if (OopFeature::try_unary(E, a[0], "__bool__", ts, false, out) || OopFeature::try_unary(E, a[0], "__len__", ts, false, out)) { out.type = TY_BOOL; return true; }
        uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
        E.emit(OP_NOT_R, dh, E.as_hw(a[0], 1)); E.emit(OP_NOT_R, dh, dh); E.commit_dst(dst, dh);
        out = Val{dst, false, 0, -1, TY_BOOL, true}; return true;
    }
    if (name == "list") {
        if (a.empty()) { out = E.call_c2(&gsl_bridge_alloc_list, Val{0, true, 0}, Val{0, true, 0}, TY_LIST, ts); return true; }
        if (a[0].type == TY_STR)  { out = E.call_c1(&gsl_bridge_str_chars, a[0], TY_LIST, ts); return true; }
        if (a[0].type == TY_STR8) { out = E.call_c1(&gsl_bridge_str8_chars, a[0], TY_LIST, ts); return true; }
        out = E.call_c1(&gsl_bridge_list_copy, a[0], TY_LIST, ts); return true;
    }
    if (name == "dict") { out = E.call_c1(&gsl_bridge_dict_alloc, Val{0, true, 0}, TY_DICT, ts); return true; }
    return false;
}

} // namespace BuiltinsFeature
} // namespace Geemeth