#pragma once
#include "../jit/ctx.hpp"
#include "str.hpp"

namespace Geemeth {

extern "C" {
int64_t gsl_bridge_list_appendleft(int64_t lp, int64_t v) noexcept;
int64_t gsl_bridge_list_popleft(int64_t lp) noexcept;
int64_t gsl_bridge_list_rotate(int64_t lp, int64_t n) noexcept;

inline int64_t gsl_bridge_alloc_list(int64_t count, int64_t init_val) noexcept {
    if (count < 0) count = 0;
    int64_t cap = std::max<int64_t>(8, count);
    int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
    if (init_val != 0) for (int64_t i = 0; i < count; ++i) buf[i] = init_val;
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(count, cap, buf));
}
inline int64_t gsl_bridge_list_set_etype(int64_t ptr, int64_t et) noexcept {
    if (auto* lo = reinterpret_cast<ListObj*>(ptr)) lo->elem_type = static_cast<uint8_t>(et);
    return 0;
}
inline int64_t gsl_bridge_list_set_tup(int64_t ptr, int64_t t) noexcept {
    if (auto* lo = reinterpret_cast<ListObj*>(ptr)) lo->is_tuple = static_cast<uint8_t>(t);
    return 0;
}
inline int64_t gsl_bridge_list_append(int64_t ptr, int64_t val) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(ptr); if (!lo) return 0;
    if (GSL_UNLIKELY(lo->len >= lo->cap)) {
        int64_t nc = std::max<int64_t>(8, lo->cap * 2);
        int64_t* nb = new int64_t[static_cast<size_t>(nc)];
        if (lo->len > 0) std::memcpy(nb, lo->data, static_cast<size_t>(lo->len) * 8);
        auto& bufs = list_alloc().buffers; bool replaced = false;
        for (size_t i = bufs.size(); i > 0; --i) if (bufs[i - 1] == lo->data) { delete[] lo->data; bufs[i - 1] = nb; replaced = true; break; }
        if (!replaced) { delete[] lo->data; bufs.push_back(nb); }
        lo->data = nb; lo->cap = nc;
    }
    lo->data[lo->len++] = val; return 0;
}
inline int64_t gsl_bridge_list_pop(int64_t ptr, int64_t idx) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(ptr);
    if (!lo || lo->len <= 0) { emit_warning("[Geemeth Warning] IndexError: pop from empty list"); return 0; }
    if (idx < 0) idx += lo->len;
    if (idx < 0 || idx >= lo->len) { emit_warning("[Geemeth Warning] IndexError: pop index out of range"); return 0; }
    int64_t v = lo->data[idx];
    for (int64_t i = idx; i + 1 < lo->len; ++i) lo->data[i] = lo->data[i + 1];
    --lo->len; return v;
}
inline int64_t gsl_bridge_list_clear(int64_t p) noexcept { if (auto* l = reinterpret_cast<ListObj*>(p)) l->len = 0; return 0; }
inline int64_t gsl_bridge_list_reverse(int64_t p) noexcept { if (auto* l = reinterpret_cast<ListObj*>(p); l && l->len > 1) std::reverse(l->data, l->data + l->len); return 0; }
inline int64_t gsl_bridge_list_sort(int64_t p, int64_t rev) noexcept {
    if (auto* l = reinterpret_cast<ListObj*>(p); l && l->len > 1) {
        if (rev) std::sort(l->data, l->data + l->len, [](int64_t a, int64_t b) { return a > b; });
        else std::sort(l->data, l->data + l->len);
    }
    return 0;
}
inline int64_t gsl_bridge_list_copy(int64_t p) noexcept {
    auto* l = reinterpret_cast<ListObj*>(p); int64_t n = l ? l->len : 0, cap = std::max<int64_t>(8, n);
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    if (n > 0) std::memcpy(b, l->data, static_cast<size_t>(n) * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b, l ? l->elem_type : TY_INT, l ? l->is_tuple : 0));
}
inline int64_t gsl_bridge_list_sorted(int64_t p, int64_t rev) noexcept { int64_t c = gsl_bridge_list_copy(p); gsl_bridge_list_sort(c, rev); return c; }
inline int64_t gsl_bridge_list_extend(int64_t p, int64_t op) noexcept { auto* l = reinterpret_cast<ListObj*>(p), *o = reinterpret_cast<ListObj*>(op); if (l && o) for (int64_t i = 0; i < o->len; ++i) gsl_bridge_list_append(p, o->data[i]); return 0; }
inline int64_t gsl_bridge_list_concat(int64_t ap, int64_t bp) noexcept {
    auto* a = reinterpret_cast<ListObj*>(ap), *b = reinterpret_cast<ListObj*>(bp);
    int64_t la = a ? a->len : 0, lb = b ? b->len : 0, cap = std::max<int64_t>(8, la + lb);
    int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
    if (la > 0) std::memcpy(buf, a->data, static_cast<size_t>(la) * 8);
    if (lb > 0) std::memcpy(buf + la, b->data, static_cast<size_t>(lb) * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(la + lb, cap, buf, a ? a->elem_type : (b ? b->elem_type : TY_INT)));
}
inline int64_t gsl_bridge_list_repeat(int64_t p, int64_t cnt) noexcept {
    if (cnt <= 0) return gsl_bridge_alloc_list(0, 0);
    auto* l = reinterpret_cast<ListObj*>(p); int64_t n = l ? l->len : 0, tot = n * cnt, cap = std::max<int64_t>(8, tot);
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    for (int64_t i = 0; i < cnt; ++i) if (n > 0) std::memcpy(b + i * n, l->data, static_cast<size_t>(n) * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(tot, cap, b, l ? l->elem_type : TY_INT));
}
inline int64_t gsl_bridge_list_insert(int64_t p, int64_t idx, int64_t val) noexcept {
    auto* l = reinterpret_cast<ListObj*>(p); if (!l) return 0;
    if (idx < 0) idx += l->len; idx = std::clamp<int64_t>(idx, 0, l->len);
    gsl_bridge_list_append(p, 0);
    for (int64_t i = l->len - 1; i > idx; --i) l->data[i] = l->data[i - 1];
    l->data[idx] = val; return 0;
}
inline int64_t gsl_bridge_list_remove(int64_t p, int64_t val) noexcept {
    auto* l = reinterpret_cast<ListObj*>(p); if (!l) return 0;
    for (int64_t i = 0; i < l->len; ++i) if (l->data[i] == val) { for (int64_t j = i; j + 1 < l->len; ++j) l->data[j] = l->data[j + 1]; --l->len; return 0; }
    emit_warning("[Geemeth Warning] ValueError: list.remove(x): x not in list"); return 0;
}
inline int64_t gsl_bridge_list_count(int64_t p, int64_t v) noexcept { auto* l = reinterpret_cast<ListObj*>(p); int64_t c = 0; if (l) for (int64_t i = 0; i < l->len; ++i) if (l->data[i] == v) ++c; return c; }
inline int64_t gsl_bridge_list_index(int64_t p, int64_t v) noexcept { auto* l = reinterpret_cast<ListObj*>(p); if (l) for (int64_t i = 0; i < l->len; ++i) if (l->data[i] == v) return i; emit_warning("[Geemeth Warning] ValueError: value is not in list"); return -1; }
inline int64_t gsl_bridge_list_slice(int64_t p, int64_t st, int64_t en) noexcept {
    auto* l = reinterpret_cast<ListObj*>(p); int64_t len = l ? l->len : 0;
    if (st < 0) st += len; if (en < 0) en += len; st = std::max<int64_t>(0, st); en = std::min<int64_t>(len, en);
    int64_t n = en > st ? en - st : 0, cap = std::max<int64_t>(8, n);
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    if (n > 0) std::memcpy(b, l->data + st, static_cast<size_t>(n) * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b, l ? l->elem_type : TY_INT, l ? l->is_tuple : 0));
}
inline int64_t gsl_bridge_list_slice_step_cur(int64_t p, int64_t st, int64_t en) noexcept {
    int64_t step = slice_step_tls(); if (step == 0) { gsl_bridge_div0(); return gsl_bridge_alloc_list(0, 0); }
    auto* l = reinterpret_cast<ListObj*>(p); int64_t len = l ? l->len : 0;
    if (step > 0) {
        st = (st == INT64_MIN) ? 0 : (st < 0 ? st + len : st); st = std::clamp<int64_t>(st, 0, len);
        en = (en == INT64_MIN) ? len : (en < 0 ? en + len : en); en = std::clamp<int64_t>(en, 0, len);
    } else {
        st = (st == INT64_MIN) ? (len - 1) : (st < 0 ? st + len : st); if (st >= len) st = len - 1;
        en = (en == INT64_MIN) ? -1 : (en < 0 ? en + len : en); if (en < -1) en = -1;
    }
    std::vector<int64_t> tmp;
    if (l) {
        if (step > 0) { for (int64_t i = st; i < en; i += step) tmp.push_back(l->data[i]); }
        else          { for (int64_t i = st; i > en; i += step) tmp.push_back(l->data[i]); }
    }
    int64_t n = static_cast<int64_t>(tmp.size()), cap = std::max<int64_t>(8, n);
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    if (n > 0) std::memcpy(b, tmp.data(), static_cast<size_t>(n) * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b, l ? l->elem_type : TY_INT, l ? l->is_tuple : 0));
}
inline int64_t gsl_bridge_list_has(int64_t p, int64_t v) noexcept { auto* l = reinterpret_cast<ListObj*>(p); if (l) for (int64_t i = 0; i < l->len; ++i) if (l->data[i] == v) return 1; return 0; }
inline int64_t gsl_bridge_list_sum(int64_t p) noexcept { auto* l = reinterpret_cast<ListObj*>(p); int64_t s = 0; if (l) for (int64_t i = 0; i < l->len; ++i) s += l->data[i]; return s; }
inline int64_t gsl_bridge_list_min(int64_t p) noexcept { auto* l = reinterpret_cast<ListObj*>(p); if (!l || l->len <= 0) return 0; int64_t m = l->data[0]; for (int64_t i = 1; i < l->len; ++i) if (l->data[i] < m) m = l->data[i]; return m; }
inline int64_t gsl_bridge_list_max(int64_t p) noexcept { auto* l = reinterpret_cast<ListObj*>(p); if (!l || l->len <= 0) return 0; int64_t m = l->data[0]; for (int64_t i = 1; i < l->len; ++i) if (l->data[i] > m) m = l->data[i]; return m; }
inline int64_t gsl_bridge_list_any(int64_t p) noexcept { auto* l = reinterpret_cast<ListObj*>(p); if (l) for (int64_t i = 0; i < l->len; ++i) if (l->data[i]) return 1; return 0; }
inline int64_t gsl_bridge_list_all(int64_t p) noexcept { auto* l = reinterpret_cast<ListObj*>(p); if (l) for (int64_t i = 0; i < l->len; ++i) if (!l->data[i]) return 0; return 1; }
inline int64_t gsl_bridge_list_to_str(int64_t ptr) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(ptr);
    std::string out; out.push_back(lo && lo->is_tuple ? '(' : '[');
    if (lo) {
        for (int64_t i = 0; i < lo->len; ++i) {
            if (i > 0) out.append(", ");
            int64_t v = lo->data[i];
            if (lo->elem_type == TY_STR8) {
                out.push_back('\'');
                out.append(reinterpret_cast<const char*>(&v), static_cast<size_t>(gsl_bridge_len_str8(static_cast<uint64_t>(v))));
                out.push_back('\'');
            } else if (lo->elem_type == TY_STR)   { out.push_back('\''); out.append(sv_from_str(v)); out.push_back('\''); }
            else if (lo->elem_type == TY_LIST)   { out.append(sv_from_str(gsl_bridge_list_to_str(v))); }
            else if (lo->elem_type == TY_FLOAT)  { char b[32]; auto [p,_] = std::to_chars(b, b+32, std::bit_cast<double>(v)); out.append(b, p); }
            else if (lo->elem_type == TY_BOOL)   out.append(v ? "True" : "False");
            else { char b[24]; auto [p,_] = std::to_chars(b, b+24, v); out.append(b, p); }
        }
        if (lo->is_tuple && lo->len == 1) out.push_back(',');
    }
    out.push_back(lo && lo->is_tuple ? ')' : ']');
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline void gsl_bridge_print_list(int64_t ptr) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(ptr);
    writer().put_char(lo && lo->is_tuple ? '(' : '[');
    if (lo) {
        for (int64_t i = 0; i < lo->len; ++i) {
            if (i > 0) writer().write_str(", ");
            int64_t v = lo->data[i];
            if (lo->elem_type == TY_STR8)     { writer().put_char('\''); writer().write_str8(static_cast<uint64_t>(v)); writer().put_char('\''); }
            else if (lo->elem_type == TY_STR) { writer().put_char('\''); gsl_bridge_print_str_arr(v); writer().put_char('\''); }
            else if (lo->elem_type == TY_LIST)  gsl_bridge_print_list(v);
            else if (lo->elem_type == TY_FLOAT) writer().write_f64(std::bit_cast<double>(v));
            else if (lo->elem_type == TY_BOOL)  writer().write_str(v ? "True" : "False");
            else writer().write_i64(v);
        }
        if (lo->is_tuple && lo->len == 1) writer().put_char(',');
    }
    writer().put_char(lo && lo->is_tuple ? ')' : ']');
}
} // extern "C"

namespace ListFeature {

inline Val build_from_vals(IrEmitter& E, std::vector<Val> elems, int ts = -1, bool is_tup = false) {
    bool has_s = false, has_s8 = false;
    for (const auto& e : elems) { if (e.type == TY_STR) has_s = true; else if (e.type == TY_STR8) has_s8 = true; }
    if (has_s && has_s8) for (auto& e : elems) if (e.type == TY_STR8) e = StrFeature::promote(E, e);

    Val res = E.call_c2(&gsl_bridge_alloc_list, Val{0, true, static_cast<int64_t>(elems.size())}, Val{0, true, 0}, TY_LIST, ts);
    for (size_t i = 0; i < elems.size(); ++i)
        E.emit(OP_ARR_SET, E.as_hw(res, 0), E.as_hw(Val{0, true, static_cast<int64_t>(i)}, 1), E.as_hw(elems[i], 2));
    if (is_tup) E.call_c2(&gsl_bridge_list_set_tup, res, Val{0, true, 1}, TY_NONE);
    if (!elems.empty() && elems[0].type != TY_INT) {
        bool same = true; for (size_t i = 1; i < elems.size(); ++i) if (elems[i].type != elems[0].type) { same = false; break; }
        if (same) E.call_c2(&gsl_bridge_list_set_etype, res, Val{0, true, static_cast<int64_t>(elems[0].type)}, TY_NONE);
    }
    return res;
}

inline Val get_item(IrEmitter& E, Val lst, std::string_view lst_name, Val idx, int ts = -1, bool tx = false) {
    bool in_b = !lst_name.empty() && E.is_inbounds(idx, lst_name);
    ValType ety = (!lst_name.empty() && E.S.ctx().list_elem_types.count(lst_name)) ? E.S.ctx().list_elem_types.at(lst_name) : TY_INT;
    int ecls    = (!lst_name.empty() && E.S.ctx().list_elem_cls.count(lst_name))   ? E.S.ctx().list_elem_cls.at(lst_name)   : -1;
    if (ety == TY_FLOAT && in_b) {
        uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp();
        E.emit(OP_XARR_GET, dx, E.as_hw(lst, 0), E.as_hw(idx, 1));
        return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    }
    uint8_t dst = (!tx && ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
    E.emit(in_b ? OP_ARR_GET : OP_ARR_GET_CHK, dh, E.as_hw(lst, 0), E.as_hw(idx, 1));
    if (ety == TY_FLOAT) {
        uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp();
        E.emit(OP_GP2X, dx, dh); return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    }
    E.commit_dst(dst, dh); return Val{dst, false, 0, ecls, ety};
}

inline void set_item(IrEmitter& E, uint8_t arr_slot, std::string_view name, Val idx, Val rhs, bool is_aug = false, bool is_sub = false) {
    bool in_b = E.is_inbounds(idx, name);
    if (!is_aug) {
        if (rhs.type == TY_FLOAT && in_b) E.emit(OP_XARR_SET, E.as_hw(Val{arr_slot,false,0}, 0), E.as_hw(idx, 1), E.as_xmm(rhs, 2));
        else E.emit(in_b ? OP_ARR_SET : OP_ARR_SET_CHK, E.as_hw(Val{arr_slot, false, 0}, 0), E.as_hw(idx, 1), E.as_hw(rhs, 2));
        return;
    }
    uint8_t cur_v = E.alloc_temp(), ch = E.dst_hw(cur_v, 2);
    E.emit(in_b ? OP_ARR_GET : OP_ARR_GET_CHK, ch, E.as_hw(Val{arr_slot, false, 0}, 0), E.as_hw(idx, 1));
    E.emit(is_sub ? OP_SUB_RR : OP_ADD_RR, ch, E.as_hw(rhs, 1));
    E.emit(in_b ? OP_ARR_SET : OP_ARR_SET_CHK, E.as_hw(Val{arr_slot, false, 0}, 0), E.as_hw(idx, 1), ch);
}

inline Val method(IrEmitter& E, Val obj, std::string_view obj_name, std::string_view mname, const std::vector<Val>& args, int ts = -1) {
    if (mname == "append" && !args.empty()) {
        if (!obj_name.empty()) {
            E.S.ctx().list_elem_types[obj_name] = args[0].type;
            if (args[0].cls_idx >= 0) E.S.ctx().list_elem_cls[obj_name] = args[0].cls_idx;
            E.S.const_list_lens.erase(obj_name);
        }
        if (args[0].type != TY_INT) E.call_c2(&gsl_bridge_list_set_etype, obj, Val{0, true, static_cast<int64_t>(args[0].type)}, TY_NONE);
        return E.call_c2(&gsl_bridge_list_append, obj, args[0], TY_NONE);
    }
    if (mname == "pop") { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c2(&gsl_bridge_list_pop, obj, args.empty() ? Val{0, true, -1} : args[0], TY_INT, ts); }
    if (mname == "appendleft" && !args.empty()) { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c2(&gsl_bridge_list_appendleft, obj, args[0], TY_NONE); }
    if (mname == "popleft") { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c1(&gsl_bridge_list_popleft, obj, TY_INT, ts); }
    if (mname == "rotate")  return E.call_c2(&gsl_bridge_list_rotate, obj, args.empty() ? Val{0, true, 1} : args[0], TY_NONE);
    if (mname == "clear")   { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c1(&gsl_bridge_list_clear, obj, TY_NONE); }
    if (mname == "reverse") return E.call_c1(&gsl_bridge_list_reverse, obj, TY_NONE);
    if (mname == "sort")    return E.call_c2(&gsl_bridge_list_sort, obj, args.empty() ? Val{0, true, 0} : args[0], TY_NONE);
    if (mname == "copy")    return E.call_c1(&gsl_bridge_list_copy, obj, TY_LIST, ts);
    if (mname == "extend" && !args.empty()) { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c2(&gsl_bridge_list_extend, obj, args[0], TY_NONE); }
    if (mname == "insert" && args.size() >= 2) { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c3(&gsl_bridge_list_insert, obj, args[0], args[1], TY_NONE); }
    if (mname == "remove" && !args.empty()) { if (!obj_name.empty()) E.S.const_list_lens.erase(obj_name); return E.call_c2(&gsl_bridge_list_remove, obj, args[0], TY_NONE); }
    if (mname == "count" && !args.empty())  return E.call_c2(&gsl_bridge_list_count, obj, args[0], TY_INT, ts, true);
    if (mname == "index" && !args.empty())  return E.call_c2(&gsl_bridge_list_index, obj, args[0], TY_INT, ts);
    E.warn("[Geemeth Warning] AttributeError: 'list' object has no attribute '" + std::string(mname) + "'");
    return Val{0, true, 0};
}

inline Val literal_or_comp(IrEmitter& E, int ts = -1) {
    auto& S = E.S;
    size_t scan = S.cur, for_pos = 0; int bd = 1;
    while (scan < S.toks.size() && bd > 0) {
        Tok st = S.toks[scan].type;
        if (st == Tok::LBracket || st == Tok::LParen || st == Tok::LBrace) ++bd;
        else if (st == Tok::RBracket || st == Tok::RParen || st == Tok::RBrace) --bd;
        else if (bd == 1 && st == Tok::For && !for_pos) for_pos = scan;
        ++scan;
    }
    size_t rbp = scan ? scan - 1 : scan;
    if (for_pos > 0) {
        size_t expr_pos = S.cur; S.cur = for_pos + 1;
        std::string lvar(S.advance().text); S.match(Tok::In);
        Val res = E.call_c2(&gsl_bridge_alloc_list, Val{0, true, 0}, Val{0, true, 0}, TY_LIST, ts);
        bool had = S.ctx().var_defined.count(lvar);
        ValType pvty = S.ctx().var_types.count(lvar) ? S.ctx().var_types.at(lvar) : TY_INT;
        uint8_t rv = E.get_var(lvar); S.ctx().var_defined.insert(lvar);
        ValType comp_ety = TY_INT;

        if (S.match(Tok::Range)) {
            S.match(Tok::LParen); Val e1 = S.cb_expr(S, -1, false), st{0, true, 0, -1, TY_INT, true}, sp;
            if (S.match(Tok::Comma)) { st = e1; sp = S.cb_expr(S, -1, false); } else sp = e1;
            S.match(Tok::RParen); S.ctx().var_types[lvar] = TY_INT;
            bool has_if = S.match(Tok::If); size_t cpos = S.cur;
            E.store_val(rv, st); uint8_t ss = E.alloc_hidden(); E.store_val(ss, sp);
            uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{rv, false, 0}, 0), E.as_hw(Val{ss, false, 0}, 1), 0);
            uint32_t lb = static_cast<uint32_t>(S.lines().size()), sj = 0;
            if (has_if) { S.cur = cpos; sj = S.cb_cond_jump(S, false, 0); }
            S.cur = expr_pos; Val ev = S.cb_expr(S, -1, false); comp_ety = ev.type;
            E.call_c2(&gsl_bridge_list_append, res, ev, TY_NONE);
            if (has_if) E.patch_jmp(sj, static_cast<uint32_t>(S.lines().size()));
            if (IrEmitter::is_hw_slot(rv)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(rv), 1); else E.emit(OP_ADD_MEM_I8, rv, 1);
            E.emit(OP_CMP_JL, E.as_hw(Val{rv, false, 0}, 0), E.as_hw(Val{ss, false, 0}, 1), lb);
            E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size())); E.free_hidden(ss);
        } else {
            Val iv = S.cb_expr(S, -1, false); ValType ety = TY_INT;
            if (iv.type == TY_STR)       { iv = E.call_c1(&gsl_bridge_str_chars, iv, TY_LIST); ety = TY_STR8; }
            else if (iv.type == TY_STR8) { iv = E.call_c1(&gsl_bridge_str8_chars, iv, TY_LIST); ety = TY_STR8; }
            S.ctx().var_types[lvar] = ety;
            bool has_if = S.match(Tok::If); size_t cpos = S.cur;
            uint8_t as = E.alloc_hidden(), is = E.alloc_hidden(), ls = E.alloc_hidden();
            E.store_val(as, iv); E.store_val(is, Val{0, true, 0});
            uint8_t lh = E.dst_hw(ls, 0); E.emit(OP_LEN_ARR, lh, E.as_hw(Val{as, false, 0}, 1)); E.commit_dst(ls, lh);
            uint32_t eg = E.emit(OP_CMP_JGE, E.as_hw(Val{is, false, 0}, 0), E.as_hw(Val{ls, false, 0}, 1), 0);
            uint32_t lb = static_cast<uint32_t>(S.lines().size()), sj = 0;
            uint8_t vh = E.dst_hw(rv, 0); E.emit(OP_ARR_GET, vh, E.as_hw(Val{as, false, 0}, 0), E.as_hw(Val{is, false, 0}, 1)); E.commit_dst(rv, vh);
            if (has_if) { S.cur = cpos; sj = S.cb_cond_jump(S, false, 0); }
            S.cur = expr_pos; Val ev = S.cb_expr(S, -1, false); comp_ety = ev.type;
            E.call_c2(&gsl_bridge_list_append, res, ev, TY_NONE);
            if (has_if) E.patch_jmp(sj, static_cast<uint32_t>(S.lines().size()));
            if (IrEmitter::is_hw_slot(is)) E.emit(OP_ADD_RI8, IrEmitter::slot_to_hw(is), 1); else E.emit(OP_ADD_MEM_I8, is, 1);
            E.emit(OP_CMP_JL, E.as_hw(Val{is, false, 0}, 0), E.as_hw(Val{ls, false, 0}, 1), lb);
            E.patch_jmp(eg, static_cast<uint32_t>(S.lines().size()));
            E.free_hidden(ls); E.free_hidden(is); E.free_hidden(as);
        }
        if (comp_ety != TY_INT) E.call_c2(&gsl_bridge_list_set_etype, res, Val{0, true, static_cast<int64_t>(comp_ety)}, TY_NONE);
        if (!had) S.ctx().var_defined.erase(lvar); else S.ctx().var_types[lvar] = pvty;
        S.cur = rbp + 1; return res;
    }

    std::vector<Val> elems;
    while (S.peek().type != Tok::RBracket && S.peek().type != Tok::Eof) { elems.push_back(S.cb_expr(S, -1, false)); S.match(Tok::Comma); }
    S.match(Tok::RBracket);
    if (S.match(Tok::Star) && elems.size() == 1) {
        Val cnt = S.cb_expr(S, -1, false);
        Val res = E.call_c2(&gsl_bridge_alloc_list, cnt, elems[0], TY_LIST, ts);
        if (elems[0].type != TY_INT) E.call_c2(&gsl_bridge_list_set_etype, res, Val{0, true, static_cast<int64_t>(elems[0].type)}, TY_NONE);
        return res;
    }
    return build_from_vals(E, std::move(elems), ts, false);
}

} // namespace ListFeature
} // namespace Geemeth