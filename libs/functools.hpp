#pragma once
#include "registry.hpp"
#include "../features/builtins.hpp"

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_functools_reduce(int64_t fn_ref, int64_t lp, int64_t init, int64_t has_init) noexcept {
    auto* l = reinterpret_cast<ListObj*>(lp);
    if (!l || l->len <= 0) return init;
    int64_t acc = has_init ? init : l->data[0];
    for (int64_t i = has_init ? 0 : 1; i < l->len; ++i) {
        acc = invoke_jit_n(fn_ref, acc, l->data[i]);
    }
    return acc;
}
inline int64_t gsl_bridge_functools_reduce3(int64_t fn_ref, int64_t lp, int64_t init) noexcept {
    return gsl_bridge_functools_reduce(fn_ref, lp, init, 1);
}
inline int64_t gsl_bridge_functools_reduce2(int64_t fn_ref, int64_t lp) noexcept {
    return gsl_bridge_functools_reduce(fn_ref, lp, 0, 0);
}
} // extern "C"

namespace FunctoolsLib {
inline constexpr std::string_view SYMS[] = {"reduce","lru_cache","cache","wraps"};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "lru_cache" || s == "cache" || s == "wraps") { out = Val{0,true,0,-1,TY_INT}; return true; }
    return false;
}
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "reduce" && a.size() >= 2) {
        if (a.size() >= 3) return E.call_c3(&gsl_bridge_functools_reduce3, a[0], a[1], a[2], TY_INT, ts);
        return E.call_c2(&gsl_bridge_functools_reduce2, a[0], a[1], TY_INT, ts);
    }
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"functools", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
} // namespace Geemeth