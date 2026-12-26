#pragma once
#include "../jit/ctx.hpp"
#include <algorithm>
#include <climits>

namespace Geemeth {

GSL_INLINE std::string_view sv_from_str(int64_t ptr) noexcept {
    if (!ptr) return {};
    const uint64_t* p = reinterpret_cast<const uint64_t*>(ptr);
    return { reinterpret_cast<const char*>(p), static_cast<size_t>(p[-1]) };
}

inline int64_t& slice_step_tls() noexcept { thread_local int64_t s = 1; return s; }

extern "C" {
inline int64_t gsl_bridge_set_slice_step(int64_t step) noexcept { slice_step_tls() = step; return 0; }
inline int64_t gsl_bridge_len_str8(uint64_t d) noexcept {
    uint64_t z = (d - 0x0101010101010101ULL) & ~d & 0x8080808080808080ULL;
    return z ? static_cast<int64_t>(std::countr_zero(z) >> 3) : 8;
}
inline int64_t gsl_bridge_len_str(int64_t ptr) noexcept {
    return ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(ptr)[-1]) : 0;
}
inline uint64_t gsl_bridge_concat_str8(uint64_t a, uint64_t b) noexcept {
    int64_t la = gsl_bridge_len_str8(a);
    return (la >= 8) ? a : ((a & ((1ULL << (la * 8)) - 1ULL)) | (b << (la * 8)));
}
inline int64_t gsl_bridge_str8_to_str(uint64_t d) noexcept {
    return alloc_str_bytes(reinterpret_cast<const char*>(&d), gsl_bridge_len_str8(d));
}
inline int64_t gsl_bridge_str_cat(int64_t ap, int64_t bp) noexcept {
    auto sa = sv_from_str(ap), sb = sv_from_str(bp);
    int64_t tot = static_cast<int64_t>(sa.size() + sb.size());
    size_t nc = static_cast<size_t>((tot + 7) >> 3); if (!nc) nc = 1;
    uint64_t* raw = str_alloc().alloc_chunks(nc);
    raw[0] = static_cast<uint64_t>(tot); raw[nc] = 0;
    char* d = reinterpret_cast<char*>(raw + 1);
    if (!sa.empty()) std::memcpy(d, sa.data(), sa.size());
    if (!sb.empty()) std::memcpy(d + sa.size(), sb.data(), sb.size());
    return reinterpret_cast<int64_t>(raw + 1);
}
inline int64_t gsl_bridge_str_repeat(int64_t ptr, int64_t cnt) noexcept {
    auto sv = sv_from_str(ptr); if (cnt <= 0 || sv.empty()) return alloc_str_bytes(nullptr, 0);
    int64_t tot = static_cast<int64_t>(sv.size()) * cnt;
    size_t nc = static_cast<size_t>((tot + 7) >> 3); if (!nc) nc = 1;
    uint64_t* raw = str_alloc().alloc_chunks(nc); raw[0] = static_cast<uint64_t>(tot); raw[nc] = 0;
    char* d = reinterpret_cast<char*>(raw + 1);
    for (int64_t i = 0; i < cnt; ++i) std::memcpy(d + i * sv.size(), sv.data(), sv.size());
    return reinterpret_cast<int64_t>(raw + 1);
}
inline int64_t gsl_bridge_str_eq(int64_t a, int64_t b) noexcept { return str_chunk_eq(a, b) ? 1 : 0; }
inline int64_t gsl_bridge_str_eq_str8(int64_t ap, uint64_t d) noexcept {
    int64_t la = gsl_bridge_len_str(ap), lb = gsl_bridge_len_str8(d);
    if (la != lb) return 0; if (!la) return 1;
    return (*reinterpret_cast<const uint64_t*>(ap) == d) ? 1 : 0;
}
inline int64_t gsl_bridge_str_in(int64_t sp, int64_t hp) noexcept {
    auto nd = sv_from_str(sp), hay = sv_from_str(hp);
    if (nd.empty()) return 1; if (nd.size() > hay.size()) return 0;
    return hay.find(nd) != std::string_view::npos ? 1 : 0;
}
inline int64_t gsl_bridge_str8_at(uint64_t d, int64_t idx) noexcept {
    int64_t len = gsl_bridge_len_str8(d), i = idx < 0 ? idx + len : idx;
    if (GSL_UNLIKELY(i < 0 || i >= len)) { emit_warning("[Geemeth Warning] IndexError: string index out of bounds"); return 0; }
    return static_cast<int64_t>((d >> (i * 8)) & 0xFFULL);
}
inline int64_t gsl_bridge_str_at(int64_t ptr, int64_t idx) noexcept {
    int64_t len = gsl_bridge_len_str(ptr), i = idx < 0 ? idx + len : idx;
    if (GSL_UNLIKELY(i < 0 || i >= len)) { emit_warning("[Geemeth Warning] IndexError: string index out of bounds"); return 0; }
    const uint64_t* c = reinterpret_cast<const uint64_t*>(ptr);
    return static_cast<int64_t>((c[i >> 3] >> ((i & 7) * 8)) & 0xFFULL);
}
inline int64_t gsl_bridge_str8_slice(uint64_t d, int64_t st, int64_t en) noexcept {
    int64_t len = gsl_bridge_len_str8(d);
    if (st < 0) st += len; if (en < 0) en += len; st = std::max<int64_t>(0, st); en = std::min<int64_t>(len, en);
    if (en <= st) return 0;
    int64_t n = en - st;
    return static_cast<int64_t>((d >> (st * 8)) & (n >= 8 ? ~0ULL : ((1ULL << (n * 8)) - 1ULL)));
}
inline int64_t gsl_bridge_str_slice(int64_t ptr, int64_t st, int64_t en) noexcept {
    int64_t len = gsl_bridge_len_str(ptr);
    if (st < 0) st += len; if (en < 0) en += len; st = std::max<int64_t>(0, st); en = std::min<int64_t>(len, en);
    return (en <= st) ? alloc_str_bytes(nullptr, 0) : alloc_str_bytes(reinterpret_cast<const char*>(ptr) + st, en - st);
}
inline int64_t gsl_bridge_str_slice_step_cur(int64_t ptr, int64_t st, int64_t en) noexcept {
    int64_t step = slice_step_tls();
    if (step == 0) { gsl_bridge_div0(); return alloc_str_bytes(nullptr, 0); }
    int64_t len = gsl_bridge_len_str(ptr);
    if (step > 0) {
        st = (st == INT64_MIN) ? 0 : (st < 0 ? st + len : st); st = std::clamp<int64_t>(st, 0, len);
        en = (en == INT64_MIN) ? len : (en < 0 ? en + len : en); en = std::clamp<int64_t>(en, 0, len);
    } else {
        st = (st == INT64_MIN) ? (len - 1) : (st < 0 ? st + len : st); if (st >= len) st = len - 1;
        en = (en == INT64_MIN) ? -1 : (en < 0 ? en + len : en); if (en < -1) en = -1;
    }
    const char* s = reinterpret_cast<const char*>(ptr); std::string out;
    if (step > 0) { for (int64_t i = st; i < en; i += step) out.push_back(s[i]); }
    else          { for (int64_t i = st; i > en; i += step) out.push_back(s[i]); }
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline int64_t gsl_bridge_str8_slice_step_cur(uint64_t d, int64_t st, int64_t en) noexcept {
    int64_t step = slice_step_tls();
    if (step == 0) { gsl_bridge_div0(); return 0; }
    int64_t len = gsl_bridge_len_str8(d);
    if (step > 0) {
        st = (st == INT64_MIN) ? 0 : (st < 0 ? st + len : st); st = std::clamp<int64_t>(st, 0, len);
        en = (en == INT64_MIN) ? len : (en < 0 ? en + len : en); en = std::clamp<int64_t>(en, 0, len);
    } else {
        st = (st == INT64_MIN) ? (len - 1) : (st < 0 ? st + len : st); if (st >= len) st = len - 1;
        en = (en == INT64_MIN) ? -1 : (en < 0 ? en + len : en); if (en < -1) en = -1;
    }
    uint64_t res = 0; int64_t wi = 0;
    if (step > 0) { for (int64_t i = st; i < en; i += step) res |= ((d >> (i * 8)) & 0xFFULL) << (wi++ * 8); }
    else          { for (int64_t i = st; i > en; i += step) res |= ((d >> (i * 8)) & 0xFFULL) << (wi++ * 8); }
    return static_cast<int64_t>(res);
}
inline int64_t gsl_bridge_str_chars(int64_t ptr) noexcept {
    int64_t len = gsl_bridge_len_str(ptr), cap = std::max<int64_t>(8, len);
    int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
    const uint64_t* c = reinterpret_cast<const uint64_t*>(ptr);
    for (int64_t i = 0; i < len; ++i) buf[i] = static_cast<int64_t>((c[i >> 3] >> ((i & 7) * 8)) & 0xFFULL);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(len, cap, buf, TY_STR8));
}
inline int64_t gsl_bridge_str8_chars(uint64_t d) noexcept {
    int64_t len = gsl_bridge_len_str8(d);
    int64_t* buf = new int64_t[8]();
    for (int64_t i = 0; i < len; ++i) buf[i] = static_cast<int64_t>((d >> (i * 8)) & 0xFFULL);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(len, 8, buf, TY_STR8));
}
inline int64_t gsl_bridge_i64_to_str(int64_t v) noexcept { char b[32]; auto [p, _] = std::to_chars(b, b + 32, v); return alloc_str_bytes(b, p - b); }
inline int64_t gsl_bridge_f64_to_str(int64_t bits) noexcept {
    double v = std::bit_cast<double>(bits); char b[48];
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    auto [p, _] = std::to_chars(b, b + 48, v); return alloc_str_bytes(b, p - b);
#else
    int n = std::snprintf(b, 48, "%.15g", v); return alloc_str_bytes(b, n > 0 ? n : 0);
#endif
}
inline int64_t gsl_bridge_bool_to_str(int64_t v) noexcept { return v ? alloc_str_bytes("True", 4) : alloc_str_bytes("False", 5); }
inline int64_t gsl_bridge_str_to_i64(int64_t ptr) noexcept { auto s = sv_from_str(ptr); int64_t v = 0; if (!s.empty()) std::from_chars(s.data(), s.data() + s.size(), v); return v; }
inline int64_t gsl_bridge_str8_to_i64(uint64_t d) noexcept { int64_t v = 0; std::from_chars(reinterpret_cast<const char*>(&d), reinterpret_cast<const char*>(&d) + gsl_bridge_len_str8(d), v); return v; }
inline int64_t gsl_bridge_str_to_f64(int64_t ptr) noexcept { auto s = sv_from_str(ptr); if (s.empty()) return 0; char b[64]; size_t n = std::min<size_t>(s.size(), 63); std::memcpy(b, s.data(), n); b[n] = '\0'; return std::bit_cast<int64_t>(std::strtod(b, nullptr)); }
inline int64_t gsl_bridge_str8_to_f64(uint64_t d) noexcept { char b[9] = {}; std::memcpy(b, &d, 8); return std::bit_cast<int64_t>(std::strtod(b, nullptr)); }
inline int64_t gsl_bridge_ord(uint64_t d, int64_t is_p) noexcept { if (!is_p) return static_cast<int64_t>(d & 0xFFULL); const uint64_t* p = reinterpret_cast<const uint64_t*>(d); return (p && p[-1]) ? static_cast<int64_t>(p[0] & 0xFFULL) : 0; }
inline int64_t gsl_bridge_chr(int64_t c) noexcept { return static_cast<int64_t>(static_cast<uint8_t>(c)); }

#define DEF_STR_CASE(fn, lo_c, hi_c, delta) \
inline int64_t fn(int64_t ptr) noexcept { \
    auto sv = sv_from_str(ptr); int64_t res = alloc_str_bytes(sv.data(), static_cast<int64_t>(sv.size())); \
    char* p = reinterpret_cast<char*>(res); \
    for (size_t i = 0; i < sv.size(); ++i) { unsigned char c = static_cast<unsigned char>(p[i]); if (c >= lo_c && c <= hi_c) p[i] = static_cast<char>(c + (delta)); } \
    return res; \
}
DEF_STR_CASE(gsl_bridge_str_upper, 'a', 'z', -32)
DEF_STR_CASE(gsl_bridge_str_lower, 'A', 'Z', +32)
#undef DEF_STR_CASE

inline int64_t gsl_bridge_str_strip(int64_t ptr) noexcept {
    auto sv = sv_from_str(ptr); size_t st = 0, en = sv.size();
    while (st < en && static_cast<unsigned char>(sv[st]) <= ' ') ++st;
    while (en > st && static_cast<unsigned char>(sv[en - 1]) <= ' ') --en;
    return alloc_str_bytes(sv.data() + st, static_cast<int64_t>(en - st));
}
inline int64_t gsl_bridge_str_lstrip(int64_t ptr) noexcept {
    auto sv = sv_from_str(ptr); size_t st = 0;
    while (st < sv.size() && static_cast<unsigned char>(sv[st]) <= ' ') ++st;
    return alloc_str_bytes(sv.data() + st, static_cast<int64_t>(sv.size() - st));
}
inline int64_t gsl_bridge_str_rstrip(int64_t ptr) noexcept {
    auto sv = sv_from_str(ptr); size_t en = sv.size();
    while (en > 0 && static_cast<unsigned char>(sv[en - 1]) <= ' ') --en;
    return alloc_str_bytes(sv.data(), static_cast<int64_t>(en));
}
inline int64_t gsl_bridge_str_find(int64_t hp, int64_t sp) noexcept { size_t p = sv_from_str(hp).find(sv_from_str(sp)); return p == std::string_view::npos ? -1 : static_cast<int64_t>(p); }
inline int64_t gsl_bridge_str_startswith(int64_t hp, int64_t pp) noexcept { auto h = sv_from_str(hp), p = sv_from_str(pp); return (h.size() >= p.size() && h.substr(0, p.size()) == p) ? 1 : 0; }
inline int64_t gsl_bridge_str_endswith(int64_t hp, int64_t sp) noexcept { auto h = sv_from_str(hp), s = sv_from_str(sp); return (h.size() >= s.size() && h.substr(h.size() - s.size()) == s) ? 1 : 0; }
inline int64_t gsl_bridge_str_count(int64_t hp, int64_t sp) noexcept {
    auto h = sv_from_str(hp), s = sv_from_str(sp); if (s.empty()) return static_cast<int64_t>(h.size() + 1);
    int64_t c = 0; for (size_t p = 0; (p = h.find(s, p)) != std::string_view::npos; p += s.size()) ++c; return c;
}
inline int64_t gsl_bridge_str_replace(int64_t hp, int64_t op, int64_t np) noexcept {
    auto h = sv_from_str(hp), os = sv_from_str(op), ns = sv_from_str(np);
    if (os.empty()) return hp; int64_t occ = gsl_bridge_str_count(hp, op); if (!occ) return hp;
    int64_t ol = static_cast<int64_t>(h.size()) + occ * (static_cast<int64_t>(ns.size()) - static_cast<int64_t>(os.size()));
    size_t nc = static_cast<size_t>((ol + 7) >> 3); if (!nc) nc = 1;
    uint64_t* raw = str_alloc().alloc_chunks(nc); raw[0] = static_cast<uint64_t>(ol); raw[nc] = 0;
    char* d = reinterpret_cast<char*>(raw + 1); size_t cp = 0, w = 0;
    while (true) {
        size_t f = h.find(os, cp);
        if (f == std::string_view::npos) { size_t r = h.size() - cp; if (r) std::memcpy(d + w, h.data() + cp, r); break; }
        if (f > cp) { std::memcpy(d + w, h.data() + cp, f - cp); w += f - cp; }
        if (!ns.empty()) { std::memcpy(d + w, ns.data(), ns.size()); w += ns.size(); }
        cp = f + os.size();
    }
    return reinterpret_cast<int64_t>(raw + 1);
}
inline int64_t gsl_bridge_str_split(int64_t hp, int64_t sp) noexcept {
    auto h = sv_from_str(hp), sep = sv_from_str(sp);
    int64_t cap = 16, len = 0; int64_t* buf = new int64_t[16];
    auto push = [&](std::string_view part) {
        if (len >= cap) { int64_t* nb = new int64_t[cap * 2]; std::memcpy(nb, buf, len * 8); delete[] buf; buf = nb; cap *= 2; }
        buf[len++] = alloc_str_bytes(part.data(), static_cast<int64_t>(part.size()));
    };
    if (sep.empty()) {
        for (size_t i = 0; i < h.size();) {
            while (i < h.size() && static_cast<unsigned char>(h[i]) <= ' ') ++i;
            if (i >= h.size()) break;
            size_t j = i; while (j < h.size() && static_cast<unsigned char>(h[j]) > ' ') ++j;
            push(h.substr(i, j - i)); i = j;
        }
    } else {
        for (size_t p = 0;;) {
            size_t f = h.find(sep, p);
            if (f == std::string_view::npos) { push(h.substr(p)); break; }
            push(h.substr(p, f - p)); p = f + sep.size();
        }
    }
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(len, cap, buf, TY_STR));
}
inline int64_t gsl_bridge_str_splitlines(int64_t hp) noexcept {
    return gsl_bridge_str_split(hp, alloc_str_bytes("\n", 1));
}
inline int64_t gsl_bridge_str_join(int64_t sp, int64_t lp) noexcept {
    auto sep = sv_from_str(sp); auto* lo = reinterpret_cast<ListObj*>(lp);
    if (!lo || lo->len <= 0) return alloc_str_bytes(nullptr, 0);
    bool is_s8 = (lo->elem_type == TY_STR8);
    int64_t tot = static_cast<int64_t>(sep.size()) * (lo->len - 1);
    for (int64_t i = 0; i < lo->len; ++i) {
        tot += is_s8 ? gsl_bridge_len_str8(static_cast<uint64_t>(lo->data[i]))
                     : static_cast<int64_t>(sv_from_str(lo->data[i]).size());
    }
    size_t nc = static_cast<size_t>((tot + 7) >> 3); if (!nc) nc = 1;
    uint64_t* raw = str_alloc().alloc_chunks(nc); raw[0] = static_cast<uint64_t>(tot); raw[nc] = 0;
    char* d = reinterpret_cast<char*>(raw + 1); size_t w = 0;
    for (int64_t i = 0; i < lo->len; ++i) {
        if (i > 0 && !sep.empty()) { std::memcpy(d + w, sep.data(), sep.size()); w += sep.size(); }
        if (is_s8) {
            uint64_t s8 = static_cast<uint64_t>(lo->data[i]);
            size_t len = static_cast<size_t>(gsl_bridge_len_str8(s8));
            if (len) { std::memcpy(d + w, &s8, len); w += len; }
        } else {
            auto el = sv_from_str(lo->data[i]);
            if (!el.empty()) { std::memcpy(d + w, el.data(), el.size()); w += el.size(); }
        }
    }
    return reinterpret_cast<int64_t>(raw + 1);
}
inline int64_t gsl_bridge_str_isdigit(int64_t p) noexcept { auto s = sv_from_str(p); if (s.empty()) return 0; for (unsigned char c : s) if (c < '0' || c > '9') return 0; return 1; }
inline int64_t gsl_bridge_str_isalpha(int64_t p) noexcept { auto s = sv_from_str(p); if (s.empty()) return 0; for (unsigned char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return 0; return 1; }
inline void gsl_bridge_print_str(const char* s) noexcept { writer().write_str(s); }
inline void gsl_bridge_print_str8(uint64_t d) noexcept { writer().write_str8(d); }
inline void gsl_bridge_print_str_arr(int64_t p) noexcept { auto s = sv_from_str(p); if (!s.empty()) writer().write_bytes(s.data(), s.size()); }
} // extern "C"

namespace StrFeature {

inline Val literal(IrEmitter& E, std::string_view s, int ts = -1) {
    if (s.size() <= 8) return Val{0, true, IrEmitter::pack_str8(s), -1, TY_STR8};
    const char* sp = E.intern_str(s);
    return E.call_c2(&alloc_str_bytes, Val{0, true, reinterpret_cast<int64_t>(sp)}, Val{0, true, static_cast<int64_t>(s.size())}, TY_STR, ts);
}

inline Val promote(IrEmitter& E, Val v) {
    if (v.type == TY_STR) return v;
    if (v.cls_idx >= 0) {
        int mi = E.S.classes[v.cls_idx].find_method("__str__");
        if (mi < 0) mi = E.S.classes[v.cls_idx].find_method("__repr__");
        if (mi >= 0) {
            const auto& m = E.S.classes[v.cls_idx].methods[mi];
            Val r = E.S.cb_call_fid(E.S, m.func_id, {v}, {}, -1, false, m.ret_cls, m.ret_type);
            return (r.type == TY_STR) ? r : (r.type == TY_STR8 ? promote(E, r) : r);
        }
    }
    if (v.type == TY_STR8) return E.call_c1(&gsl_bridge_str8_to_str, v, TY_STR);
    if (v.type == TY_FLOAT) {
        uint8_t xr = E.as_xmm(v, 0); E.emit(OP_X2GP, 1, xr);
        uint8_t dst = E.alloc_temp(), dh = E.dst_hw(dst, 0);
        E.emit(OP_CALL_I64_1, dh, 1, reinterpret_cast<uint64_t>(&gsl_bridge_f64_to_str));
        E.commit_dst(dst, dh); return Val{dst, false, 0, -1, TY_STR};
    }
    if (v.type == TY_BOOL) {
        if (v.is_const) return promote(E, Val{0, true, IrEmitter::pack_str8(v.imm ? "True" : "False"), -1, TY_STR8});
        return E.call_c1(&gsl_bridge_bool_to_str, v, TY_STR);
    }
    if (v.type == TY_NONE) return literal(E, "None");
    if (v.type == TY_DICT && E.S.cb_dict_to_str) return E.call_c1(E.S.cb_dict_to_str, v, TY_STR);
    if (v.type == TY_LIST && E.S.cb_list_to_str) return E.call_c1(E.S.cb_list_to_str, v, TY_STR);
    if (v.type == TY_SET  && E.S.cb_set_to_str)  return E.call_c1(E.S.cb_set_to_str,  v, TY_STR);
    return E.call_c1(&gsl_bridge_i64_to_str, v, TY_STR);
}

inline Val concat(IrEmitter& E, Val a, Val b, int ts = -1) {
    if (a.type == TY_STR8 && b.type == TY_STR8 && a.is_const && b.is_const) {
        if (gsl_bridge_len_str8(a.imm) + gsl_bridge_len_str8(b.imm) <= 8)
            return Val{0, true, static_cast<int64_t>(gsl_bridge_concat_str8(a.imm, b.imm)), -1, TY_STR8};
    }
    return E.call_c2(&gsl_bridge_str_cat, promote(E, a), promote(E, b), TY_STR, ts);
}

inline Val eq(IrEmitter& E, Val a, Val b, bool ne, int ts = -1) {
    Val res = (a.type == TY_STR && b.type == TY_STR)
        ? E.call_c2(&gsl_bridge_str_eq, a, b, TY_BOOL, ts, true)
        : E.call_c2(&gsl_bridge_str_eq_str8, a.type == TY_STR ? a : b, a.type == TY_STR ? b : a, TY_BOOL, ts, true);
    if (ne) { uint8_t dh = E.dst_hw(res.slot, 0); E.emit(OP_NOT_R, dh, dh); E.commit_dst(res.slot, dh); }
    return res;
}

inline Val len(IrEmitter& E, Val s, int ts = -1) {
    if (s.type == TY_STR8) return s.is_const ? Val{0, true, gsl_bridge_len_str8(s.imm), -1, TY_INT, true} : E.call_c1(&gsl_bridge_len_str8, s, TY_INT, ts, true);
    return E.call_c1(&gsl_bridge_len_str, s, TY_INT, ts, true);
}

inline Val at(IrEmitter& E, Val s, Val idx, int ts = -1) {
    if (s.type == TY_STR8 && s.is_const && idx.is_const) {
        int64_t l = gsl_bridge_len_str8(s.imm), i = idx.imm < 0 ? idx.imm + l : idx.imm;
        if (i >= 0 && i < l) return Val{0, true, static_cast<int64_t>((static_cast<uint64_t>(s.imm) >> (i * 8)) & 0xFFULL), -1, TY_STR8};
        E.warn("[Geemeth Warning] IndexError: string index out of bounds"); return Val{0, true, 0, -1, TY_STR8};
    }
    if (s.type == TY_STR8) return E.call_c2(&gsl_bridge_str8_at, s, idx, TY_STR8, ts);
    return E.call_c2(&gsl_bridge_str_at, s, idx, TY_STR8, ts);
}

inline Val slice(IrEmitter& E, Val s, Val st, Val en, int ts = -1, Val step = Val{0, true, 1}) {
    if (step.is_const && step.imm == 1) {
        return (s.type == TY_STR8)
            ? E.call_c3(&gsl_bridge_str8_slice, s, st, en, TY_STR8, ts)
            : E.call_c3(&gsl_bridge_str_slice, s, st, en, TY_STR, ts);
    }
    E.call_c1(&gsl_bridge_set_slice_step, step, TY_NONE);
    return (s.type == TY_STR8)
        ? E.call_c3(&gsl_bridge_str8_slice_step_cur, s, st, en, TY_STR8, ts)
        : E.call_c3(&gsl_bridge_str_slice_step_cur, s, st, en, TY_STR, ts);
}

inline Val method(IrEmitter& E, Val obj, std::string_view mname, const std::vector<Val>& args, int ts = -1) {
    Val s = promote(E, obj);
    if (mname == "hexdigest") return s;
    #define M1(name, fn, rt, u31) if (mname == name) return E.call_c1(&fn, s, rt, ts, u31)
    #define M2(name, fn, rt, u31) if (mname == name && !args.empty()) return E.call_c2(&fn, s, promote(E, args[0]), rt, ts, u31)
    M1("upper", gsl_bridge_str_upper, TY_STR, false);
    M1("lower", gsl_bridge_str_lower, TY_STR, false);
    M1("strip", gsl_bridge_str_strip, TY_STR, false);
    M1("lstrip", gsl_bridge_str_lstrip, TY_STR, false);
    M1("rstrip", gsl_bridge_str_rstrip, TY_STR, false);
    M1("splitlines", gsl_bridge_str_splitlines, TY_LIST, false);
    M1("isdigit", gsl_bridge_str_isdigit, TY_BOOL, true);
    M1("isalpha", gsl_bridge_str_isalpha, TY_BOOL, true);
    M2("find", gsl_bridge_str_find, TY_INT, false);
    M2("startswith", gsl_bridge_str_startswith, TY_BOOL, true);
    M2("endswith", gsl_bridge_str_endswith, TY_BOOL, true);
    M2("count", gsl_bridge_str_count, TY_INT, true);
    #undef M1
    #undef M2
    if (mname == "replace" && args.size() >= 2) return E.call_c3(&gsl_bridge_str_replace, s, promote(E, args[0]), promote(E, args[1]), TY_STR, ts);
    if (mname == "split") { Val sep = args.empty() ? Val{0, true, 0, -1, TY_STR8} : args[0]; return E.call_c2(&gsl_bridge_str_split, s, promote(E, sep), TY_LIST, ts); }
    if (mname == "join" && !args.empty()) return E.call_c2(&gsl_bridge_str_join, s, args[0], TY_STR, ts);
    return Val{0, true, 0};
}

} // namespace StrFeature
} // namespace Geemeth