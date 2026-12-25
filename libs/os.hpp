// === libs/os.hpp ===
#pragma once
#include "registry.hpp"
#include "../features/str.hpp"
#if defined(_WIN32)
#include <process.h>
#else
#include <sys/stat.h>
#endif

namespace Geemeth {
extern "C" {
inline int64_t gsl_bridge_os_cpu_count() noexcept { unsigned n = std::thread::hardware_concurrency(); return n ? static_cast<int64_t>(n) : 1; }
inline int64_t gsl_bridge_os_getpid() noexcept {
#if defined(_WIN32)
    return static_cast<int64_t>(::_getpid());
#else
    return static_cast<int64_t>(::getpid());
#endif
}
inline int64_t gsl_bridge_os_remove(int64_t pp) noexcept { auto s = sv_from_str(pp); if (s.empty() || s.size() >= 512) return -1; char b[512]; std::memcpy(b, s.data(), s.size()); b[s.size()] = '\0'; return std::remove(b); }
inline int64_t gsl_bridge_os_getenv(int64_t np) noexcept { auto s = sv_from_str(np); if (s.empty() || s.size() >= 256) return alloc_str_bytes(nullptr, 0); char b[256]; std::memcpy(b, s.data(), s.size()); b[s.size()] = '\0'; const char* v = std::getenv(b); return v ? alloc_str_bytes(v, static_cast<int64_t>(std::strlen(v))) : alloc_str_bytes(nullptr, 0); }
}
namespace OsLib {
inline constexpr std::string_view SYMS[] = {"cpu_count","getpid","remove","getenv"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "cpu_count") return E.call_c0(&gsl_bridge_os_cpu_count, TY_INT, ts);
    if (fn == "getpid")    return E.call_c0(&gsl_bridge_os_getpid, TY_INT, ts);
    if (fn == "remove" && !a.empty()) return E.call_c1(&gsl_bridge_os_remove, StrFeature::promote(E, a[0]), TY_INT, ts);
    if (fn == "getenv" && !a.empty()) return E.call_c1(&gsl_bridge_os_getenv, StrFeature::promote(E, a[0]), TY_STR, ts);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"os", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
}
