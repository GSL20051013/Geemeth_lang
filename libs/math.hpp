#pragma once
#include "registry.hpp"
#include "../features/builtins.hpp"
#include <cmath>
#include <limits>
#include <numeric>

namespace Geemeth {

extern "C" {
#define DEF_M1(name, cfn) inline int64_t gsl_bridge_math_##name(int64_t b) noexcept { return std::bit_cast<int64_t>(cfn(std::bit_cast<double>(b))); }
#define DEF_M2(name, cfn) inline int64_t gsl_bridge_math_##name(int64_t a, int64_t b) noexcept { return std::bit_cast<int64_t>(cfn(std::bit_cast<double>(a), std::bit_cast<double>(b))); }
#define DEF_MI(name, cfn) inline int64_t gsl_bridge_math_##name(int64_t b) noexcept { return static_cast<int64_t>(cfn(std::bit_cast<double>(b))); }
DEF_M1(sin,std::sin) DEF_M1(cos,std::cos) DEF_M1(tan,std::tan) DEF_M1(asin,std::asin) DEF_M1(acos,std::acos) DEF_M1(atan,std::atan)
DEF_M1(sinh,std::sinh) DEF_M1(cosh,std::cosh) DEF_M1(tanh,std::tanh) DEF_M1(log,std::log) DEF_M1(log10,std::log10) DEF_M1(log2,std::log2)
DEF_M1(exp,std::exp) DEF_M1(fabs,std::fabs)
DEF_M2(atan2,std::atan2) DEF_M2(hypot,std::hypot) DEF_M2(fmod,std::fmod) DEF_M2(copysign,std::copysign)
DEF_MI(floor,std::floor) DEF_MI(ceil,std::ceil) DEF_MI(trunc,std::trunc)
inline int64_t gsl_bridge_math_deg(int64_t b) noexcept { return std::bit_cast<int64_t>(std::bit_cast<double>(b) * (180.0 / 3.14159265358979323846)); }
inline int64_t gsl_bridge_math_rad(int64_t b) noexcept { return std::bit_cast<int64_t>(std::bit_cast<double>(b) * (3.14159265358979323846 / 180.0)); }
inline int64_t gsl_bridge_math_isnan(int64_t b) noexcept { return std::isnan(std::bit_cast<double>(b)) ? 1 : 0; }
inline int64_t gsl_bridge_math_isinf(int64_t b) noexcept { return std::isinf(std::bit_cast<double>(b)) ? 1 : 0; }
inline int64_t gsl_bridge_math_gcd(int64_t a, int64_t b) noexcept { return std::gcd(a, b); }
inline int64_t gsl_bridge_math_lcm(int64_t a, int64_t b) noexcept { return std::lcm(a, b); }
inline int64_t gsl_bridge_math_factorial(int64_t n) noexcept { int64_t r = 1; for (int64_t i = 2; i <= n; ++i) r *= i; return r; }
inline int64_t gsl_bridge_math_perm(int64_t n, int64_t k) noexcept { if (k < 0 || k > n) return 0; int64_t r = 1; for (int64_t i = 0; i < k; ++i) r *= (n - i); return r; }
inline int64_t gsl_bridge_math_comb(int64_t n, int64_t k) noexcept { if (k < 0 || k > n) return 0; if (k > n - k) k = n - k; int64_t r = 1; for (int64_t i = 1; i <= k; ++i) r = (r * (n - i + 1)) / i; return r; }
#undef DEF_M1
#undef DEF_M2
#undef DEF_MI
} // extern "C"

namespace MathLib {
inline constexpr std::string_view SYMS[] = {
    "sqrt","sin","cos","tan","asin","acos","atan","atan2","sinh","cosh","tanh",
    "log","log10","log2","exp","pow","fabs","hypot","fmod","copysign","degrees","radians",
    "floor","ceil","trunc","isnan","isinf","gcd","lcm","factorial","perm","comb","pi","e","tau","inf","nan"
};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "pi")  { out = Val{0, true, std::bit_cast<int64_t>(3.14159265358979323846), -1, TY_FLOAT}; return true; }
    if (s == "e")   { out = Val{0, true, std::bit_cast<int64_t>(2.71828182845904523536), -1, TY_FLOAT}; return true; }
    if (s == "tau") { out = Val{0, true, std::bit_cast<int64_t>(6.28318530717958647692), -1, TY_FLOAT}; return true; }
    if (s == "inf") { out = Val{0, true, std::bit_cast<int64_t>(std::numeric_limits<double>::infinity()), -1, TY_FLOAT}; return true; }
    if (s == "nan") { out = Val{0, true, std::bit_cast<int64_t>(std::numeric_limits<double>::quiet_NaN()), -1, TY_FLOAT}; return true; }
    return false;
}
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool tx) {
    if (fn == "sqrt" && !a.empty()) {
        Val fx = E.promote_float(a[0]);
        if (fx.is_const) return Val{0, true, std::bit_cast<int64_t>(std::sqrt(std::bit_cast<double>(fx.imm))), -1, TY_FLOAT};
        uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp();
        E.emit(OP_XSQRT_R, dx, E.as_xmm(fx, 0)); return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    }
    #define F1(n, b) if (fn == n) return E.call_f1(&b, a.empty() ? Val{0,true,0,-1,TY_FLOAT} : a[0], ts, tx)
    #define F2(n, b) if (fn == n) return E.call_f2(&b, a.size()>0?a[0]:Val{0,true,0,-1,TY_FLOAT}, a.size()>1?a[1]:Val{0,true,0,-1,TY_FLOAT}, ts, tx)
    F1("sin",gsl_bridge_math_sin); F1("cos",gsl_bridge_math_cos); F1("tan",gsl_bridge_math_tan);
    F1("asin",gsl_bridge_math_asin); F1("acos",gsl_bridge_math_acos); F1("atan",gsl_bridge_math_atan);
    F1("sinh",gsl_bridge_math_sinh); F1("cosh",gsl_bridge_math_cosh); F1("tanh",gsl_bridge_math_tanh);
    F1("log",gsl_bridge_math_log); F1("log10",gsl_bridge_math_log10); F1("log2",gsl_bridge_math_log2);
    F1("exp",gsl_bridge_math_exp); F1("fabs",gsl_bridge_math_fabs);
    F1("degrees",gsl_bridge_math_deg); F1("radians",gsl_bridge_math_rad);
    F2("atan2",gsl_bridge_math_atan2); F2("pow",gsl_bridge_pow_f64); F2("hypot",gsl_bridge_math_hypot);
    F2("fmod",gsl_bridge_math_fmod); F2("copysign",gsl_bridge_math_copysign);
    #undef F1
    #undef F2
    if (fn == "floor" || fn == "ceil" || fn == "trunc") {
        Val fx = E.promote_float(a.empty() ? Val{0,true,0,-1,TY_FLOAT} : a[0]);
        return E.call_c1(fn=="floor"?&gsl_bridge_math_floor:(fn=="ceil"?&gsl_bridge_math_ceil:&gsl_bridge_math_trunc), fx, TY_INT, ts);
    }
    if (fn == "isnan" || fn == "isinf") {
        Val fx = E.promote_float(a.empty() ? Val{0,true,0,-1,TY_FLOAT} : a[0]);
        return E.call_c1(fn=="isnan"?&gsl_bridge_math_isnan:&gsl_bridge_math_isinf, fx, TY_BOOL, ts, true);
    }
    if (fn == "gcd" && a.size() >= 2) return E.call_c2(&gsl_bridge_math_gcd, a[0], a[1], TY_INT, ts);
    if (fn == "lcm" && a.size() >= 2) return E.call_c2(&gsl_bridge_math_lcm, a[0], a[1], TY_INT, ts);
    if (fn == "factorial" && !a.empty()) return E.call_c1(&gsl_bridge_math_factorial, a[0], TY_INT, ts);
    if (fn == "perm" && a.size() >= 2) return E.call_c2(&gsl_bridge_math_perm, a[0], a[1], TY_INT, ts);
    if (fn == "comb" && a.size() >= 2) return E.call_c2(&gsl_bridge_math_comb, a[0], a[1], TY_INT, ts);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"math", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
} // namespace MathLib
} // namespace Geemeth