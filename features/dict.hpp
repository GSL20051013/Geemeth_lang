#pragma once
#include "../jit/ctx.hpp"
#include "str.hpp"

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_dict_alloc(int64_t sk) noexcept { return reinterpret_cast<int64_t>(dict_alloc().alloc_map(sk != 0)); }
inline int64_t gsl_bridge_dict_get(int64_t d, int64_t k) noexcept {
    uint64_t out = 0; if (!reinterpret_cast<FlatMap*>(d)->try_get(static_cast<uint64_t>(k), out)) { emit_warning("[Geemeth Warning] KeyError: key not found in dict"); return 0; }
    return static_cast<int64_t>(out);
}
inline int64_t gsl_bridge_dict_get_def(int64_t d, int64_t k, int64_t def) noexcept {
    uint64_t out = 0; return reinterpret_cast<FlatMap*>(d)->try_get(static_cast<uint64_t>(k), out) ? static_cast<int64_t>(out) : def;
}
inline int64_t gsl_bridge_dict_set(int64_t d, int64_t k, int64_t v) noexcept { reinterpret_cast<FlatMap*>(d)->set(static_cast<uint64_t>(k), static_cast<uint64_t>(v)); return v; }
inline int64_t gsl_bridge_dict_setdefault(int64_t d, int64_t k, int64_t def) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(d); uint64_t out = 0;
    if (m->try_get(static_cast<uint64_t>(k), out)) return static_cast<int64_t>(out);
    m->set(static_cast<uint64_t>(k), static_cast<uint64_t>(def)); return def;
}
inline int64_t gsl_bridge_dict_has(int64_t d, int64_t k) noexcept { uint64_t out = 0; return reinterpret_cast<FlatMap*>(d)->try_get(static_cast<uint64_t>(k), out) ? 1 : 0; }
inline int64_t gsl_bridge_dict_len(int64_t d) noexcept { return reinterpret_cast<FlatMap*>(d)->size(); }
inline int64_t gsl_bridge_dict_clear(int64_t d) noexcept { reinterpret_cast<FlatMap*>(d)->clear(); return 0; }
inline int64_t gsl_bridge_dict_keys(int64_t d) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(d); int64_t n = m->size(), cap = std::max<int64_t>(8, n), wi = 0;
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    m->for_each([&](uint64_t k, uint64_t) { b[wi++] = static_cast<int64_t>(k); });
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b, m->str_keys ? TY_STR : TY_INT));
}
inline int64_t gsl_bridge_dict_values(int64_t d) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(d); int64_t n = m->size(), cap = std::max<int64_t>(8, n), wi = 0;
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    m->for_each([&](uint64_t, uint64_t v) { b[wi++] = static_cast<int64_t>(v); });
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b));
}
inline int64_t gsl_bridge_dict_items(int64_t d) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(d); int64_t n = m->size(), cap = std::max<int64_t>(8, n), wi = 0;
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    m->for_each([&](uint64_t k, uint64_t v) {
        int64_t* pair = new int64_t[8]();
        pair[0] = static_cast<int64_t>(k); pair[1] = static_cast<int64_t>(v);
        b[wi++] = reinterpret_cast<int64_t>(list_alloc().alloc_list(2, 8, pair, m->str_keys ? TY_STR : TY_INT, 1));
    });
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b, TY_LIST));
}
inline int64_t gsl_bridge_dict_update(int64_t dd, int64_t sd) noexcept {
    auto* dst = reinterpret_cast<FlatMap*>(dd), *src = reinterpret_cast<FlatMap*>(sd);
    if (dst && src) src->for_each([&](uint64_t k, uint64_t v) { dst->set(k, v); }); return 0;
}
inline int64_t gsl_bridge_dict_copy(int64_t sd) noexcept {
    auto* src = reinterpret_cast<FlatMap*>(sd); auto* dst = dict_alloc().alloc_map(src ? src->str_keys : false);
    if (src) src->for_each([&](uint64_t k, uint64_t v) { dst->set(k, v); }); return reinterpret_cast<int64_t>(dst);
}
inline int64_t gsl_bridge_dict_pop(int64_t d, int64_t k) noexcept {
    uint64_t out = 0;
    if (!reinterpret_cast<FlatMap*>(d)->erase(static_cast<uint64_t>(k), out)) { emit_warning("[Geemeth Warning] KeyError: pop key not found in dict"); return 0; }
    return static_cast<int64_t>(out);
}
inline int64_t gsl_bridge_dict_to_str(int64_t ptr) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(ptr); if (!m) return alloc_str_bytes("{}", 2);
    std::string out = "{"; bool first = true;
    m->for_each([&](uint64_t k, uint64_t v) {
        if (!first) out.append(", "); first = false;
        if (m->str_keys) { out.push_back('\''); out.append(sv_from_str(static_cast<int64_t>(k))); out.push_back('\''); }
        else { char b[24]; auto [p,_] = std::to_chars(b, b + 24, static_cast<int64_t>(k)); out.append(b, p); }
        out.append(": ");
        char b[24]; auto [p,_] = std::to_chars(b, b + 24, static_cast<int64_t>(v)); out.append(b, p);
    });
    out.push_back('}');
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline void gsl_bridge_print_dict(int64_t ptr) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(ptr); if (!m) { writer().write_str("{}"); return; }
    writer().put_char('{'); bool first = true;
    m->for_each([&](uint64_t k, uint64_t v) {
        if (!first) writer().write_str(", "); first = false;
        if (m->str_keys) { writer().put_char('\''); gsl_bridge_print_str_arr(static_cast<int64_t>(k)); writer().put_char('\''); }
        else writer().write_i64(static_cast<int64_t>(k));
        writer().write_str(": "); writer().write_i64(static_cast<int64_t>(v));
    });
    writer().put_char('}');
}
} // extern "C"

namespace DictFeature {

inline Val normalize_key(IrEmitter& E, Val k, bool* is_str_key = nullptr) {
    if (k.type == TY_STR8) { if (is_str_key) *is_str_key = true; return StrFeature::promote(E, k); }
    if (k.type == TY_STR)  { if (is_str_key) *is_str_key = true; return k; }
    if (k.type == TY_FLOAT) return Val{0, true, static_cast<int64_t>(IrEmitter::canonical_f64_bits(k)), -1, TY_FLOAT};
    return k;
}

inline std::string const_key_id(Val k) {
    if (k.type == TY_FLOAT) return "f:" + std::to_string(IrEmitter::canonical_f64_bits(k));
    if (k.type == TY_STR8)  return "s:" + std::string(reinterpret_cast<const char*>(&k.imm), static_cast<size_t>(gsl_bridge_len_str8(static_cast<uint64_t>(k.imm))));
    return "i:" + std::to_string(k.imm);
}

inline bool parse_const_key(const std::vector<Token>& toks, size_t& idx, std::string& kid, Val& ov) noexcept {
    if (idx >= toks.size()) return false;
    const Token& tk = toks[idx];
    if (tk.type == Tok::IntLit) { kid = "i:" + std::to_string(tk.val); ov = Val{0, true, tk.val, -1, TY_INT, tk.val >= 0 && tk.val <= 0x7FFFFFFFLL}; ++idx; return true; }
    if (tk.type == Tok::True || tk.type == Tok::False) { kid = "i:" + std::to_string(tk.val); ov = Val{0, true, tk.val, -1, TY_BOOL, true}; ++idx; return true; }
    if (tk.type == Tok::FloatLit) { uint64_t r = static_cast<uint64_t>(tk.val); if (!(r << 1)) r = 0; kid = "f:" + std::to_string(r); ov = Val{0, true, static_cast<int64_t>(r), -1, TY_FLOAT}; ++idx; return true; }
    if (tk.type == Tok::Minus && idx + 1 < toks.size()) {
        const Token& nt = toks[idx + 1];
        if (nt.type == Tok::IntLit) { int64_t v = -nt.val; kid = "i:" + std::to_string(v); ov = Val{0, true, v, -1, TY_INT, v >= 0 && v <= 0x7FFFFFFFLL}; idx += 2; return true; }
        if (nt.type == Tok::FloatLit) { double d = -std::bit_cast<double>(nt.val); uint64_t r = std::bit_cast<uint64_t>(d); if (!(r << 1)) r = 0; kid = "f:" + std::to_string(r); ov = Val{0, true, static_cast<int64_t>(r), -1, TY_FLOAT}; idx += 2; return true; }
    }
    if (tk.type == Tok::StrLit) {
        kid = "s:"; kid.append(tk.text);
        ov = tk.text.size() <= 8 ? Val{0, true, IrEmitter::pack_str8(tk.text), -1, TY_STR8} : Val{0, true, 0, -1, TY_STR};
        ++idx; return true;
    }
    return false;
}

inline bool can_unroll(const CompilerState& S, std::string_view dname, size_t bpos, StrFlatSet& keys, bool& len_st) {
    keys.clear(); len_st = true; size_t i = bpos;
    if (i >= S.toks.size() || S.toks[i].type != Tok::LBrace) return false;
    ++i;
    while (i < S.toks.size() && S.toks[i].type != Tok::RBrace) {
        std::string kid; Val kv; if (!parse_const_key(S.toks, i, kid, kv)) return false;
        keys.insert(kid); if (keys.size() > 8) return false;
        if (i >= S.toks.size() || S.toks[i].type != Tok::Colon) return false;
        ++i; int pd = 0;
        while (i < S.toks.size()) {
            Tok tt = S.toks[i].type;
            if (tt == Tok::LParen || tt == Tok::LBracket || tt == Tok::LBrace) ++pd;
            else if (tt == Tok::RParen || tt == Tok::RBracket) { if (pd > 0) --pd; }
            else if (tt == Tok::RBrace) { if (!pd) break; --pd; }
            else if (tt == Tok::Comma && !pd) { ++i; break; }
            ++i;
        }
    }
    if (i >= S.toks.size() || S.toks[i].type != Tok::RBrace) return false; ++i;
    int bd = 0, cd = 0;
    for (; i < S.toks.size(); ++i) {
        const Token& tk = S.toks[i]; if (tk.type == Tok::Eof) break;
        if (tk.type == Tok::Def || tk.type == Tok::Class) {
            if (!bd && S.ctx_stack.size() > 1) break;
            ++i; while (i < S.toks.size() && S.toks[i].type != Tok::Indent && S.toks[i].type != Tok::Eof) ++i;
            int d = (i < S.toks.size() && S.toks[i].type == Tok::Indent) ? 1 : 0;
            while (++i < S.toks.size() && d > 0) { if (S.toks[i].type == Tok::Indent) ++d; else if (S.toks[i].type == Tok::Dedent) --d; }
            --i; continue;
        }
        if (tk.type == Tok::If || tk.type == Tok::Elif || tk.type == Tok::Else || tk.type == Tok::While || tk.type == Tok::For || tk.type == Tok::PFor) ++cd;
        if (tk.type == Tok::Indent) ++bd;
        else if (tk.type == Tok::Dedent) { if (!bd && S.ctx_stack.size() > 1) break; if (bd > 0) --bd; if (cd > 0) --cd; }
        else if (tk.type == Tok::Ident && tk.text == dname) {
            if (i > 0 && S.toks[i - 1].type == Tok::Dot) continue;
            Tok pt = i > 0 ? S.toks[i - 1].type : Tok::Eof, nt = i + 1 < S.toks.size() ? S.toks[i + 1].type : Tok::Eof;
            if (i >= 2 && S.toks[i - 2].type == Tok::Len && pt == Tok::LParen && nt == Tok::RParen) continue;
            if (pt == Tok::In && nt != Tok::LBracket) {
                size_t kb = (i >= 3 && S.toks[i - 2].type == Tok::Not) ? i - 3 : i - 2;
                Tok kt = S.toks[kb].type;
                if (kt == Tok::IntLit || kt == Tok::StrLit || kt == Tok::FloatLit || kt == Tok::True || kt == Tok::False) continue;
                return false;
            }
            if (nt == Tok::LBracket) {
                size_t ki = i + 2; std::string kid; Val kv;
                if (!parse_const_key(S.toks, ki, kid, kv) || ki >= S.toks.size() || S.toks[ki].type != Tok::RBracket) return false;
                if (!keys.count(kid)) { if (cd > 0) len_st = false; keys.insert(kid); if (keys.size() > 8) return false; }
                i = ki; continue;
            }
            return false;
        }
    }
    return true;
}

inline Val literal(IrEmitter& E, int ts = -1) {
    auto& S = E.S;
    std::vector<std::pair<Val, Val>> items; bool has_str = false;
    while (S.peek().type != Tok::RBrace && S.peek().type != Tok::Eof) {
        Val k = normalize_key(E, S.cb_expr(S, -1, false), &has_str);
        S.match(Tok::Colon);
        Val v = S.cb_expr(S, -1, false);
        items.push_back({k, v}); S.match(Tok::Comma);
    }
    S.match(Tok::RBrace);
    Val d = E.call_c1(&gsl_bridge_dict_alloc, Val{0, true, has_str ? 1 : 0}, TY_DICT, ts);
    for (const auto& [k, v] : items) E.call_c3(&gsl_bridge_dict_set, d, k, v, TY_NONE);
    return d;
}

inline Val method(IrEmitter& E, Val obj, std::string_view mname, const std::vector<Val>& args, int ts = -1) {
    if ((mname == "get" || mname == "setdefault") && !args.empty()) {
        Val k = normalize_key(E, args[0]), dv = args.size() >= 2 ? args[1] : Val{0, true, 0};
        return E.call_c3(mname == "get" ? &gsl_bridge_dict_get_def : &gsl_bridge_dict_setdefault, obj, k, dv, TY_INT, ts);
    }
    if (mname == "pop" && !args.empty()) return E.call_c2(&gsl_bridge_dict_pop, obj, normalize_key(E, args[0]), TY_INT, ts);
    if (mname == "clear")  return E.call_c1(&gsl_bridge_dict_clear, obj, TY_NONE);
    if (mname == "keys")   return E.call_c1(&gsl_bridge_dict_keys, obj, TY_LIST, ts);
    if (mname == "values") return E.call_c1(&gsl_bridge_dict_values, obj, TY_LIST, ts);
    if (mname == "items")  return E.call_c1(&gsl_bridge_dict_items, obj, TY_LIST, ts);
    if (mname == "update" && !args.empty()) return E.call_c2(&gsl_bridge_dict_update, obj, args[0], TY_NONE);
    if (mname == "copy")   return E.call_c1(&gsl_bridge_dict_copy, obj, TY_DICT, ts);
    return Val{0, true, 0};
}

} // namespace DictFeature
} // namespace Geemeth