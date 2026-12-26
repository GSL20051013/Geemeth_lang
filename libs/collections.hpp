#pragma once
#include "registry.hpp"
#include "../features/list.hpp"
#include "../features/dict.hpp"

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_counter_from_list(int64_t lp) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(lp);
    bool is_str = (lo && lo->elem_type == TY_STR);
    auto* m = dict_alloc().alloc_map(is_str || (lo && lo->elem_type == TY_STR8));
    if (lo) {
        for (int64_t i = 0; i < lo->len; ++i) {
            uint64_t k = (lo->elem_type == TY_STR8)
                ? static_cast<uint64_t>(gsl_bridge_str8_to_str(static_cast<uint64_t>(lo->data[i])))
                : static_cast<uint64_t>(lo->data[i]);
            uint64_t cur = 0;
            m->try_get(k, cur);
            m->set(k, cur + 1);
        }
    }
    return reinterpret_cast<int64_t>(m);
}
inline int64_t gsl_bridge_list_appendleft(int64_t lp, int64_t v) noexcept {
    return gsl_bridge_list_insert(lp, 0, v);
}
inline int64_t gsl_bridge_list_popleft(int64_t lp) noexcept {
    return gsl_bridge_list_pop(lp, 0);
}
inline int64_t gsl_bridge_list_rotate(int64_t lp, int64_t n) noexcept {
    auto* l = reinterpret_cast<ListObj*>(lp);
    if (!l || l->len <= 1) return 0;
    int64_t k = ((n % l->len) + l->len) % l->len;
    if (k > 0) std::rotate(l->data, l->data + (l->len - k), l->data + l->len);
    return 0;
}
} // extern "C"

namespace CollectionsLib {
inline constexpr std::string_view SYMS[] = {"deque","Counter","defaultdict","OrderedDict"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "deque") {
        if (a.empty()) return E.call_c2(&gsl_bridge_alloc_list, Val{0,true,0}, Val{0,true,0}, TY_LIST, ts);
        Val lst = a[0];
        if (lst.type == TY_STR)       lst = E.call_c1(&gsl_bridge_str_chars, lst, TY_LIST);
        else if (lst.type == TY_STR8) lst = E.call_c1(&gsl_bridge_str8_chars, lst, TY_LIST);
        return E.call_c1(&gsl_bridge_list_copy, lst, TY_LIST, ts);
    }
    if (fn == "Counter") {
        if (a.empty()) return E.call_c1(&gsl_bridge_dict_alloc, Val{0,true,0}, TY_DICT, ts);
        Val lst = a[0];
        if (lst.type == TY_STR)       lst = E.call_c1(&gsl_bridge_str_chars, lst, TY_LIST);
        else if (lst.type == TY_STR8) lst = E.call_c1(&gsl_bridge_str8_chars, lst, TY_LIST);
        return E.call_c1(&gsl_bridge_counter_from_list, lst, TY_DICT, ts);
    }
    if (fn == "defaultdict" || fn == "OrderedDict") {
        return E.call_c1(&gsl_bridge_dict_alloc, Val{0,true,0}, TY_DICT, ts);
    }
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"collections", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
} // namespace Geemeth