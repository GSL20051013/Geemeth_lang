#pragma once
#include "registry.hpp"
#include "../features/list.hpp"
#include "../features/builtins.hpp"

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_iter_product2(int64_t ap, int64_t bp) noexcept {
    auto* a = reinterpret_cast<ListObj*>(ap), *b = reinterpret_cast<ListObj*>(bp);
    int64_t la = a ? a->len : 0, lb = b ? b->len : 0, tot = la * lb, cap = std::max<int64_t>(8, tot), wi = 0;
    int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
    for (int64_t i = 0; i < la; ++i) for (int64_t j = 0; j < lb; ++j) {
        int64_t* pr = new int64_t[8](); pr[0] = a->data[i]; pr[1] = b->data[j];
        buf[wi++] = reinterpret_cast<int64_t>(list_alloc().alloc_list(2, 8, pr, a->elem_type, 1));
    }
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(tot, cap, buf, TY_LIST));
}
inline int64_t gsl_bridge_iter_combinations(int64_t lp, int64_t r) noexcept {
    auto* l = reinterpret_cast<ListObj*>(lp); int64_t n = l ? l->len : 0;
    if (r < 0 || r > n) return gsl_bridge_alloc_list(0, 0);
    if (r == 0) {
        int64_t* empty_b = new int64_t[8](); empty_b[0] = reinterpret_cast<int64_t>(list_alloc().alloc_list(0, 8, new int64_t[8](), TY_INT, 1));
        return reinterpret_cast<int64_t>(list_alloc().alloc_list(1, 8, empty_b, TY_LIST));
    }
    std::vector<int64_t> out; std::vector<int64_t> idx(static_cast<size_t>(r));
    for (int64_t i = 0; i < r; ++i) idx[static_cast<size_t>(i)] = i;
    while (true) {
        int64_t* tup = new int64_t[static_cast<size_t>(std::max<int64_t>(8, r))]();
        for (int64_t k = 0; k < r; ++k) tup[k] = l->data[idx[static_cast<size_t>(k)]];
        out.push_back(reinterpret_cast<int64_t>(list_alloc().alloc_list(r, std::max<int64_t>(8, r), tup, l->elem_type, 1)));
        int64_t i = r - 1; while (i >= 0 && idx[static_cast<size_t>(i)] == i + n - r) --i;
        if (i < 0) break;
        ++idx[static_cast<size_t>(i)];
        for (int64_t j = i + 1; j < r; ++j) idx[static_cast<size_t>(j)] = idx[static_cast<size_t>(j - 1)] + 1;
    }
    int64_t m = static_cast<int64_t>(out.size()), cap = std::max<int64_t>(8, m);
    int64_t* b = new int64_t[static_cast<size_t>(cap)](); if (m > 0) std::memcpy(b, out.data(), m * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(m, cap, b, TY_LIST));
}
inline int64_t gsl_bridge_iter_permutations(int64_t lp, int64_t r) noexcept {
    auto* l = reinterpret_cast<ListObj*>(lp); int64_t n = l ? l->len : 0;
    if (r < 0) r = n; if (r > n) return gsl_bridge_alloc_list(0, 0);
    std::vector<int64_t> out, pool(static_cast<size_t>(n));
    for (int64_t i = 0; i < n; ++i) pool[static_cast<size_t>(i)] = i;
    auto push_perm = [&]() {
        int64_t* tup = new int64_t[static_cast<size_t>(std::max<int64_t>(8, r))]();
        for (int64_t k = 0; k < r; ++k) tup[k] = l->data[pool[static_cast<size_t>(k)]];
        out.push_back(reinterpret_cast<int64_t>(list_alloc().alloc_list(r, std::max<int64_t>(8, r), tup, l->elem_type, 1)));
    };
    std::vector<int64_t> c(static_cast<size_t>(n), 0);
    // Use std::next_permutation on indices; skip duplicate r-prefixes when r < n
    if (r == n) {
        do { push_perm(); } while (std::next_permutation(pool.begin(), pool.end()));
    } else {
        std::vector<int64_t> cur(static_cast<size_t>(r)); std::vector<bool> used(static_cast<size_t>(n), false);
        auto dfs = [&](auto& self, int64_t d) -> void {
            if (d == r) {
                int64_t* tup = new int64_t[static_cast<size_t>(std::max<int64_t>(8, r))]();
                for (int64_t k = 0; k < r; ++k) tup[k] = l->data[cur[static_cast<size_t>(k)]];
                out.push_back(reinterpret_cast<int64_t>(list_alloc().alloc_list(r, std::max<int64_t>(8, r), tup, l->elem_type, 1)));
                return;
            }
            for (int64_t i = 0; i < n; ++i) if (!used[static_cast<size_t>(i)]) {
                used[static_cast<size_t>(i)] = true; cur[static_cast<size_t>(d)] = i;
                self(self, d + 1); used[static_cast<size_t>(i)] = false;
            }
        };
        dfs(dfs, 0);
    }
    int64_t m = static_cast<int64_t>(out.size()), cap = std::max<int64_t>(8, m);
    int64_t* b = new int64_t[static_cast<size_t>(cap)](); if (m > 0) std::memcpy(b, out.data(), m * 8);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(m, cap, b, TY_LIST));
}
} // extern "C"

namespace ItertoolsLib {
inline constexpr std::string_view SYMS[] = {"chain","islice","repeat","product","permutations","combinations"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "chain") {
        Val res = E.call_c2(&gsl_bridge_alloc_list, Val{0,true,0}, Val{0,true,0}, TY_LIST, ts);
        for (Val v : a) E.call_c2(&gsl_bridge_list_extend, res, v, TY_NONE);
        return res;
    }
    if (fn == "repeat" && a.size() >= 2) return E.call_c2(&gsl_bridge_alloc_list, a[1], a[0], TY_LIST, ts);
    if (fn == "islice" && a.size() >= 2) {
        Val st{0,true,0}, en = a[1], step{0,true,1};
        if (a.size() >= 3) { st = a[1]; en = a[2]; }
        if (a.size() >= 4) step = a[3];
        if (step.is_const && step.imm == 1) return E.call_c3(&gsl_bridge_list_slice, a[0], st, en, TY_LIST, ts);
        E.call_c1(&gsl_bridge_set_slice_step, step, TY_NONE);
        return E.call_c3(&gsl_bridge_list_slice_step_cur, a[0], st, en, TY_LIST, ts);
    }
    if (fn == "product" && a.size() >= 2)      return E.call_c2(&gsl_bridge_iter_product2, a[0], a[1], TY_LIST, ts);
    if (fn == "combinations" && a.size() >= 2) return E.call_c2(&gsl_bridge_iter_combinations, a[0], a[1], TY_LIST, ts);
    if (fn == "permutations" && !a.empty())    return E.call_c2(&gsl_bridge_iter_permutations, a[0], a.size()>=2?a[1]:Val{0,true,-1}, TY_LIST, ts);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"itertools", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
} // namespace Geemeth