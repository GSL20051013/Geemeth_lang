#pragma once
#include "registry.hpp"
#include "../features/builtins.hpp"
#include <cmath>
#include <limits>
#include <numeric>

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_math_floor(int64_t b) noexcept { return static_cast<int64_t>(std::floor(std::bit_cast<double>(b))); }
inline int64_t gsl_bridge_math_ceil(int64_t b)  noexcept { return static_cast<int64_t>(std::ceil(std::bit_cast<double>(b))); }
inline int64_t gsl_bridge_math_trunc(int64_t b) noexcept { return static_cast<int64_t>(std::trunc(std::bit_cast<double>(b))); }
inline double  gsl_bridge_math_deg(double x)    noexcept { return x * (180.0 / 3.14159265358979323846); }
inline double  gsl_bridge_math_rad(double x)    noexcept { return x * (3.14159265358979323846 / 180.0); }
inline int64_t gsl_bridge_math_isnan(int64_t b) noexcept { return std::isnan(std::bit_cast<double>(b)) ? 1 : 0; }
inline int64_t gsl_bridge_math_isinf(int64_t b) noexcept { return std::isinf(std::bit_cast<double>(b)) ? 1 : 0; }
inline int64_t gsl_bridge_math_gcd(int64_t a, int64_t b) noexcept { return std::gcd(a, b); }
inline int64_t gsl_bridge_math_lcm(int64_t a, int64_t b) noexcept { return std::lcm(a, b); }
inline int64_t gsl_bridge_math_factorial(int64_t n) noexcept { int64_t r = 1; for (int64_t i = 2; i <= n; ++i) r *= i; return r; }
inline int64_t gsl_bridge_math_perm(int64_t n, int64_t k) noexcept { if (k < 0 || k > n) return 0; int64_t r = 1; for (int64_t i = 0; i < k; ++i) r *= (n - i); return r; }
inline int64_t gsl_bridge_math_comb(int64_t n, int64_t k) noexcept { if (k < 0 || k > n) return 0; if (k > n - k) k = n - k; int64_t r = 1; for (int64_t i = 1; i <= k; ++i) r = (r * (n - i + 1)) / i; return r; }
}

namespace MathLib {
#define MATH_F1_LIST(X) X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) X(sinh) X(cosh) X(tanh) X(log) X(log10) X(log2) X(exp) X(fabs)
#define MATH_F2_LIST(X) X(atan2) X(pow) X(hypot) X(fmod) X(copysign)
inline constexpr std::string_view SYMS[] = {
    MATH_F1_LIST(GSL_AS_STR) MATH_F2_LIST(GSL_AS_STR)
    "sqrt","degrees","radians","floor","ceil","trunc","isnan","isinf","gcd","lcm","factorial","perm","comb","pi","e","tau","inf","nan"
};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "pi")  { out = Val{0,true,std::bit_cast<int64_t>(3.14159265358979323846),-1,TY_FLOAT}; return true; }
    if (s == "e")   { out = Val{0,true,std::bit_cast<int64_t>(2.71828182845904523536),-1,TY_FLOAT}; return true; }
    if (s == "tau") { out = Val{0,true,std::bit_cast<int64_t>(6.28318530717958647692),-1,TY_FLOAT}; return true; }
    if (s == "inf") { out = Val{0,true,std::bit_cast<int64_t>(std::numeric_limits<double>::infinity()),-1,TY_FLOAT}; return true; }
    if (s == "nan") { out = Val{0,true,std::bit_cast<int64_t>(std::numeric_limits<double>::quiet_NaN()),-1,TY_FLOAT}; return true; }
    return false;
}
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool tx) {
    Val a0 = a.empty() ? Val{0,true,0,-1,TY_FLOAT} : a[0];
    Val a1 = a.size() > 1 ? a[1] : Val{0,true,0,-1,TY_FLOAT};
    if (fn == "sqrt") {
        Val fx = E.promote_float(a0);
        if (fx.is_const) return Val{0, true, std::bit_cast<int64_t>(std::sqrt(std::bit_cast<double>(fx.imm))), -1, TY_FLOAT};
        uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : E.alloc_xtemp();
        E.emit(OP_XSQRT_R, dx, E.as_xmm(fx, 0)); return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    }
    #define DO_F1(n) if (fn == #n) return E.call_f1(static_cast<double(*)(double)>(&std::n), a0, ts, tx);
    #define DO_F2(n) if (fn == #n) return E.call_f2(static_cast<double(*)(double,double)>(&std::n), a0, a1, ts, tx);
    MATH_F1_LIST(DO_F1) MATH_F2_LIST(DO_F2)
    #undef DO_F1
    #undef DO_F2
    if (fn == "degrees") return E.call_f1(&gsl_bridge_math_deg, a0, ts, tx);
    if (fn == "radians") return E.call_f1(&gsl_bridge_math_rad, a0, ts, tx);
    if (fn == "floor" || fn == "ceil" || fn == "trunc")
        return E.call_c1(fn=="floor"?&gsl_bridge_math_floor:(fn=="ceil"?&gsl_bridge_math_ceil:&gsl_bridge_math_trunc), E.promote_float(a0), TY_INT, ts);
    if (fn == "isnan" || fn == "isinf")
        return E.call_c1(fn=="isnan"?&gsl_bridge_math_isnan:&gsl_bridge_math_isinf, E.promote_float(a0), TY_BOOL, ts, true);
    if (fn == "gcd" && a.size() >= 2)   return E.call_c2(&gsl_bridge_math_gcd, a0, a1, TY_INT, ts);
    if (fn == "lcm" && a.size() >= 2)   return E.call_c2(&gsl_bridge_math_lcm, a0, a1, TY_INT, ts);
    if (fn == "factorial" && !a.empty()) return E.call_c1(&gsl_bridge_math_factorial, a0, TY_INT, ts);
    if (fn == "perm" && a.size() >= 2)  return E.call_c2(&gsl_bridge_math_perm, a0, a1, TY_INT, ts);
    if (fn == "comb" && a.size() >= 2)  return E.call_c2(&gsl_bridge_math_comb, a0, a1, TY_INT, ts);
    return Val{0, true, 0};
}
GSL_REG_LIB("math", nullptr)
#undef MATH_F1_LIST
#undef MATH_F2_LIST
}
} // namespace Geemeth