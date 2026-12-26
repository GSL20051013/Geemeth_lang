#pragma once
#include "registry.hpp"
#include "../features/str.hpp"
#include <climits>

namespace Geemeth {
extern "C" {
inline void gsl_bridge_sys_exit(int64_t c) noexcept { writer().flush(); std::exit(static_cast<int>(c)); }
inline int64_t gsl_bridge_sys_argv() noexcept {
    int64_t n = g_cli_argc > 1 ? (g_cli_argc - 1) : 0, cap = std::max<int64_t>(8, n);
    int64_t* b = new int64_t[static_cast<size_t>(cap)]();
    for (int64_t i = 0; i < n; ++i) b[i] = alloc_str_bytes(g_cli_argv[i + 1], static_cast<int64_t>(std::strlen(g_cli_argv[i + 1])));
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, b, TY_STR));
}
inline int64_t gsl_bridge_sys_path() noexcept {
    int64_t* b = new int64_t[8]();
    b[0] = alloc_str_bytes(".", 1);
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(1, 8, b, TY_STR));
}
inline int64_t gsl_bridge_sys_verinfo() noexcept {
    int64_t* b = new int64_t[8](); b[0] = 3; b[1] = 11; b[2] = 0;
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(3, 8, b, TY_INT, 1));
}
}
namespace SysLib {
inline constexpr std::string_view SYMS[] = {"exit","maxsize","platform","argv","path","version_info","version"};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "maxsize")  { out = Val{0,true,INT64_MAX,-1,TY_INT}; return true; }
#if defined(_WIN32)
    if (s == "platform") { out = Val{0,true,IrEmitter::pack_str8("win32"),-1,TY_STR8}; return true; }
#elif defined(__APPLE__)
    if (s == "platform") { out = Val{0,true,IrEmitter::pack_str8("darwin"),-1,TY_STR8}; return true; }
#else
    if (s == "platform") { out = Val{0,true,IrEmitter::pack_str8("linux"),-1,TY_STR8}; return true; }
#endif
    return false;
}
inline bool emit_prop(IrEmitter& E, std::string_view s, int ts, Val& out) {
    if (s == "argv")         { out = E.call_c0(&gsl_bridge_sys_argv, TY_LIST, ts); return true; }
    if (s == "path")         { out = E.call_c0(&gsl_bridge_sys_path, TY_LIST, ts); return true; }
    if (s == "version_info") { out = E.call_c0(&gsl_bridge_sys_verinfo, TY_LIST, ts); return true; }
    if (s == "version")      { out = StrFeature::literal(E, "3.11.0 (Geemeth JIT)", ts); return true; }
    return false;
}
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int, bool) {
    if (fn == "exit") return E.call_v1(&gsl_bridge_sys_exit, a.empty() ? Val{0,true,0} : a[0]);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"sys", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call, &emit_prop});
}
}