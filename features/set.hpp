#pragma once
#include "../jit/ctx.hpp"
#include "str.hpp"

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_set_alloc(int64_t str_keys) noexcept {
    return reinterpret_cast<int64_t>(dict_alloc().alloc_map(str_keys != 0));
}
inline int64_t gsl_bridge_set_from_list(int64_t lp) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(lp);
    bool is_str = (lo && lo->elem_type == TY_STR);
    auto* m = dict_alloc().alloc_map(is_str);
    if (lo) {
        if (lo->elem_type == TY_STR8) {
            m->str_keys = true;
            for (int64_t i = 0; i < lo->len; ++i) m->set(static_cast<uint64_t>(gsl_bridge_str8_to_str(static_cast<uint64_t>(lo->data[i]))), 1);
        } else {
            for (int64_t i = 0; i < lo->len; ++i) m->set(static_cast<uint64_t>(lo->data[i]), 1);
        }
    }
    return reinterpret_cast<int64_t>(m);
}
inline int64_t gsl_bridge_set_add(int64_t s, int64_t v) noexcept {
    reinterpret_cast<FlatMap*>(s)->set(static_cast<uint64_t>(v), 1); return 0;
}
inline int64_t gsl_bridge_set_discard(int64_t s, int64_t v) noexcept {
    uint64_t out = 0; reinterpret_cast<FlatMap*>(s)->erase(static_cast<uint64_t>(v), out); return 0;
}
inline int64_t gsl_bridge_set_remove(int64_t s, int64_t v) noexcept {
    uint64_t out = 0;
    if (!reinterpret_cast<FlatMap*>(s)->erase(static_cast<uint64_t>(v), out)) {
        exc_state().code = EXC_KEY;
        std::snprintf(exc_state().msg, sizeof(exc_state().msg), "KeyError in set.remove");
        emit_warning("[Geemeth Warning] KeyError: element not found in set.remove()");
    }
    return 0;
}
inline int64_t gsl_bridge_set_pop(int64_t s) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(s); uint64_t k_found = 0; bool ok = false;
    m->for_each([&](uint64_t k, uint64_t) { if (!ok) { k_found = k; ok = true; } });
    if (!ok) { emit_warning("[Geemeth Warning] KeyError: pop from an empty set"); return 0; }
    uint64_t out = 0; m->erase(k_found, out);
    return static_cast<int64_t>(k_found);
}
inline int64_t gsl_bridge_set_update(int64_t dst_s, int64_t src_s) noexcept {
    auto* dst = reinterpret_cast<FlatMap*>(dst_s), *src = reinterpret_cast<FlatMap*>(src_s);
    if (dst && src) src->for_each([&](uint64_t k, uint64_t) { dst->set(k, 1); });
    return 0;
}
inline int64_t gsl_bridge_set_union(int64_t a_s, int64_t b_s) noexcept {
    auto* a = reinterpret_cast<FlatMap*>(a_s), *b = reinterpret_cast<FlatMap*>(b_s);
    auto* out = dict_alloc().alloc_map(a ? a->str_keys : (b ? b->str_keys : false));
    if (a) a->for_each([&](uint64_t k, uint64_t) { out->set(k, 1); });
    if (b) b->for_each([&](uint64_t k, uint64_t) { out->set(k, 1); });
    return reinterpret_cast<int64_t>(out);
}
inline int64_t gsl_bridge_set_inter(int64_t a_s, int64_t b_s) noexcept {
    auto* a = reinterpret_cast<FlatMap*>(a_s), *b = reinterpret_cast<FlatMap*>(b_s);
    auto* out = dict_alloc().alloc_map(a ? a->str_keys : false);
    if (a && b) a->for_each([&](uint64_t k, uint64_t) { uint64_t d = 0; if (b->try_get(k, d)) out->set(k, 1); });
    return reinterpret_cast<int64_t>(out);
}
inline int64_t gsl_bridge_set_diff(int64_t a_s, int64_t b_s) noexcept {
    auto* a = reinterpret_cast<FlatMap*>(a_s), *b = reinterpret_cast<FlatMap*>(b_s);
    auto* out = dict_alloc().alloc_map(a ? a->str_keys : false);
    if (a) a->for_each([&](uint64_t k, uint64_t) { uint64_t d = 0; if (!b || !b->try_get(k, d)) out->set(k, 1); });
    return reinterpret_cast<int64_t>(out);
}
inline int64_t gsl_bridge_set_symdiff(int64_t a_s, int64_t b_s) noexcept {
    auto* a = reinterpret_cast<FlatMap*>(a_s), *b = reinterpret_cast<FlatMap*>(b_s);
    auto* out = dict_alloc().alloc_map(a ? a->str_keys : (b ? b->str_keys : false));
    if (a) a->for_each([&](uint64_t k, uint64_t) { uint64_t d = 0; if (!b || !b->try_get(k, d)) out->set(k, 1); });
    if (b) b->for_each([&](uint64_t k, uint64_t) { uint64_t d = 0; if (!a || !a->try_get(k, d)) out->set(k, 1); });
    return reinterpret_cast<int64_t>(out);
}
inline int64_t gsl_bridge_set_to_str(int64_t ptr) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(ptr);
    if (!m || m->size() == 0) return alloc_str_bytes("set()", 5);
    std::string out = "{"; bool first = true;
    m->for_each([&](uint64_t k, uint64_t) {
        if (!first) out.append(", "); first = false;
        if (m->str_keys) { out.push_back('\''); out.append(sv_from_str(static_cast<int64_t>(k))); out.push_back('\''); }
        else { char b[24]; auto [p,_] = std::to_chars(b, b + 24, static_cast<int64_t>(k)); out.append(b, p); }
    });
    out.push_back('}');
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline void gsl_bridge_print_set(int64_t ptr) noexcept {
    auto* m = reinterpret_cast<FlatMap*>(ptr);
    if (!m || m->size() == 0) { writer().write_str("set()"); return; }
    writer().put_char('{'); bool first = true;
    m->for_each([&](uint64_t k, uint64_t) {
        if (!first) writer().write_str(", "); first = false;
        if (m->str_keys) { writer().put_char('\''); gsl_bridge_print_str_arr(static_cast<int64_t>(k)); writer().put_char('\''); }
        else writer().write_i64(static_cast<int64_t>(k));
    });
    writer().put_char('}');
}
} // extern "C"

namespace SetFeature {

inline Val normalize_elem(IrEmitter& E, Val v, bool* is_str = nullptr) {
    if (v.type == TY_STR8) { if (is_str) *is_str = true; return StrFeature::promote(E, v); }
    if (v.type == TY_STR)  { if (is_str) *is_str = true; return v; }
    if (v.type == TY_FLOAT) return Val{0, true, static_cast<int64_t>(IrEmitter::canonical_f64_bits(v)), -1, TY_FLOAT};
    return v;
}

inline Val build_from_vals(IrEmitter& E, const std::vector<Val>& elems, int ts = -1) {
    bool has_str = false;
    std::vector<Val> norm; norm.reserve(elems.size());
    for (Val v : elems) norm.push_back(normalize_elem(E, v, &has_str));
    Val s = E.call_c1(&gsl_bridge_set_alloc, Val{0, true, has_str ? 1 : 0}, TY_SET, ts);
    for (Val v : norm) E.call_c2(&gsl_bridge_set_add, s, v, TY_NONE);
    return s;
}

inline Val method(IrEmitter& E, Val obj, std::string_view mname, const std::vector<Val>& args, int ts = -1) {
    if (mname == "add" && !args.empty())          return E.call_c2(&gsl_bridge_set_add, obj, normalize_elem(E, args[0]), TY_NONE);
    if (mname == "discard" && !args.empty())      return E.call_c2(&gsl_bridge_set_discard, obj, normalize_elem(E, args[0]), TY_NONE);
    if (mname == "remove" && !args.empty())       return E.call_c2(&gsl_bridge_set_remove, obj, normalize_elem(E, args[0]), TY_NONE);
    if (mname == "pop")                           return E.call_c1(&gsl_bridge_set_pop, obj, TY_INT, ts);
    if (mname == "clear")                         return E.call_c1(&gsl_bridge_dict_clear, obj, TY_NONE);
    if (mname == "copy")                          return E.call_c1(&gsl_bridge_dict_copy, obj, TY_SET, ts);
    if (mname == "update" && !args.empty())       return E.call_c2(&gsl_bridge_set_update, obj, args[0], TY_NONE);
    if (mname == "union" && !args.empty())        return E.call_c2(&gsl_bridge_set_union, obj, args[0], TY_SET, ts);
    if (mname == "intersection" && !args.empty()) return E.call_c2(&gsl_bridge_set_inter, obj, args[0], TY_SET, ts);
    if (mname == "difference" && !args.empty())   return E.call_c2(&gsl_bridge_set_diff, obj, args[0], TY_SET, ts);
    return Val{0, true, 0};
}

} // namespace SetFeature
} // namespace Geemeth