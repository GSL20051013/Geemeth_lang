// === libs/sys.hpp ===
#pragma once
#include "registry.hpp"
#include <climits>

namespace Geemeth {
extern "C" { inline void gsl_bridge_sys_exit(int64_t c) noexcept { writer().flush(); std::exit(static_cast<int>(c)); } }
namespace SysLib {
inline constexpr std::string_view SYMS[] = {"exit","maxsize"};
inline bool get_const(std::string_view s, Val& out) noexcept { if (s == "maxsize") { out = Val{0,true,INT64_MAX,-1,TY_INT}; return true; } return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int, bool) {
    if (fn == "exit") return E.call_v1(&gsl_bridge_sys_exit, a.empty() ? Val{0,true,0} : a[0]);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"sys", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
}