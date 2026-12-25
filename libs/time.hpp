// === libs/time.hpp ===
#pragma once
#include "registry.hpp"

namespace Geemeth {
extern "C" {
inline int64_t gsl_bridge_time_now() noexcept { return std::bit_cast<int64_t>(static_cast<double>(now_ns()) / 1'000'000'000.0); }
inline int64_t gsl_bridge_time_now_ns() noexcept { return static_cast<int64_t>(now_ns()); }
inline void gsl_bridge_time_sleep(int64_t sb) noexcept { double s = std::bit_cast<double>(sb); if (s > 0) std::this_thread::sleep_for(std::chrono::duration<double>(s)); }
}
namespace TimeLib {
inline constexpr std::string_view SYMS[] = {"time","perf_counter","monotonic","time_ns","perf_counter_ns","monotonic_ns","sleep"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool tx) {
    if (fn == "time" || fn == "perf_counter" || fn == "monotonic") return E.call_f0(&gsl_bridge_time_now, ts, tx);
    if (fn == "time_ns" || fn == "perf_counter_ns" || fn == "monotonic_ns") return E.call_c0(&gsl_bridge_time_now_ns, TY_INT, ts);
    if (fn == "sleep" && !a.empty()) return E.call_v1(&gsl_bridge_time_sleep, E.promote_float(a[0]));
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"time", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
}