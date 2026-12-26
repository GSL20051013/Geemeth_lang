#pragma once
#include "registry.hpp"
#include "../features/str.hpp"
#include "../features/list.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <direct.h>
#include <process.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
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
inline int64_t gsl_bridge_os_getcwd() noexcept {
    char buf[1024];
#if defined(_WIN32)
    if (!::_getcwd(buf, sizeof(buf))) return alloc_str_bytes(".", 1);
#else
    if (!::getcwd(buf, sizeof(buf))) return alloc_str_bytes(".", 1);
#endif
    return alloc_str_bytes(buf, static_cast<int64_t>(std::strlen(buf)));
}
inline int64_t gsl_bridge_os_remove(int64_t pp) noexcept {
    auto s = sv_from_str(pp); if (s.empty() || s.size() >= 1024) return -1;
    char b[1024]; std::memcpy(b, s.data(), s.size()); b[s.size()] = '\0'; return std::remove(b);
}
inline int64_t gsl_bridge_os_makedirs(int64_t pp) noexcept {
    auto s = sv_from_str(pp); if (s.empty() || s.size() >= 1024) return -1;
    std::string p(s);
    for (size_t i = 1; i <= p.size(); ++i) if (i == p.size() || p[i] == '/' || p[i] == '\\') {
        char saved = p[i]; p[i] = '\0';
#if defined(_WIN32)
        ::_mkdir(p.c_str());
#else
        ::mkdir(p.c_str(), 0755);
#endif
        p[i] = saved;
    }
    return 0;
}
inline int64_t gsl_bridge_os_getenv(int64_t np) noexcept {
    auto s = sv_from_str(np); if (s.empty() || s.size() >= 256) return alloc_str_bytes(nullptr, 0);
    char b[256]; std::memcpy(b, s.data(), s.size()); b[s.size()] = '\0';
    const char* v = std::getenv(b); return v ? alloc_str_bytes(v, static_cast<int64_t>(std::strlen(v))) : alloc_str_bytes(nullptr, 0);
}
inline int64_t gsl_bridge_os_listdir(int64_t pp) noexcept {
    auto s = sv_from_str(pp); std::string path = s.empty() ? "." : std::string(s); ListBuilder lb;
#if defined(_WIN32)
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((path + "\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (std::strcmp(fd.cFileName,".") && std::strcmp(fd.cFileName,"..")) lb.push(alloc_str_bytes(fd.cFileName, static_cast<int64_t>(std::strlen(fd.cFileName)))); } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    if (DIR* d = ::opendir(path.c_str())) {
        while (dirent* ent = ::readdir(d)) if (std::strcmp(ent->d_name,".") && std::strcmp(ent->d_name,"..")) lb.push(alloc_str_bytes(ent->d_name, static_cast<int64_t>(std::strlen(ent->d_name))));
        ::closedir(d);
    }
#endif
    return lb.finish(TY_STR);
}
inline int64_t gsl_bridge_path_stat_mode(int64_t pp, int64_t mode) noexcept { // 0=exists, 1=isdir, 2=isfile
    auto s = sv_from_str(pp); if (s.empty() || s.size() >= 1024) return 0;
    char b[1024]; std::memcpy(b, s.data(), s.size()); b[s.size()] = '\0';
#if defined(_WIN32)
    DWORD a = GetFileAttributesA(b); if (a == INVALID_FILE_ATTRIBUTES) return 0;
    return mode == 0 ? 1 : (mode == 1 ? ((a & FILE_ATTRIBUTE_DIRECTORY) != 0) : ((a & FILE_ATTRIBUTE_DIRECTORY) == 0));
#else
    struct stat st; if (::stat(b, &st) != 0) return 0;
    return mode == 0 ? 1 : (mode == 1 ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
#endif
}
inline int64_t gsl_bridge_path_exists(int64_t p) noexcept { return gsl_bridge_path_stat_mode(p, 0); }
inline int64_t gsl_bridge_path_isdir(int64_t p)  noexcept { return gsl_bridge_path_stat_mode(p, 1); }
inline int64_t gsl_bridge_path_isfile(int64_t p) noexcept { return gsl_bridge_path_stat_mode(p, 2); }
inline int64_t gsl_bridge_path_join(int64_t ap, int64_t bp) noexcept {
    auto a = sv_from_str(ap), b = sv_from_str(bp);
    if (a.empty()) return alloc_str_bytes(b.data(), static_cast<int64_t>(b.size()));
    if (b.empty()) return alloc_str_bytes(a.data(), static_cast<int64_t>(a.size()));
    if (b[0] == '/' || b[0] == '\\' || (b.size() > 1 && b[1] == ':')) return alloc_str_bytes(b.data(), static_cast<int64_t>(b.size()));
    std::string out(a);
    if (out.back() != '/' && out.back() != '\\') out.push_back(ABI_WIN64 ? '\\' : '/');
    out.append(b); return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline int64_t gsl_bridge_path_dirname(int64_t pp) noexcept { auto s = sv_from_str(pp); size_t i = s.find_last_of("/\\"); return (i == std::string_view::npos) ? alloc_str_bytes("", 0) : alloc_str_bytes(s.data(), static_cast<int64_t>(i)); }
inline int64_t gsl_bridge_path_basename(int64_t pp) noexcept { auto s = sv_from_str(pp); size_t i = s.find_last_of("/\\"); if (i == std::string_view::npos) return pp; auto b = s.substr(i + 1); return alloc_str_bytes(b.data(), static_cast<int64_t>(b.size())); }
inline int64_t gsl_bridge_path_abspath(int64_t pp) noexcept {
    auto s = sv_from_str(pp); if (s.empty() || s.size() >= 1024) return pp;
    char in[1024], out[1024]; std::memcpy(in, s.data(), s.size()); in[s.size()] = '\0';
#if defined(_WIN32)
    if (_fullpath(out, in, sizeof(out))) return alloc_str_bytes(out, static_cast<int64_t>(std::strlen(out)));
#else
    if (::realpath(in, out)) return alloc_str_bytes(out, static_cast<int64_t>(std::strlen(out)));
#endif
    return gsl_bridge_path_join(gsl_bridge_os_getcwd(), pp);
}
inline int64_t gsl_bridge_path_splitext(int64_t pp) noexcept {
    auto s = sv_from_str(pp); size_t dot = s.rfind('.'), sep = s.find_last_of("/\\");
    if (dot == std::string_view::npos || (sep != std::string_view::npos && dot < sep)) dot = s.size();
    int64_t* pair = new int64_t[8]();
    pair[0] = alloc_str_bytes(s.data(), static_cast<int64_t>(dot));
    pair[1] = alloc_str_bytes(s.data() + dot, static_cast<int64_t>(s.size() - dot));
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(2, 8, pair, TY_STR, 1));
}
} // extern "C"

namespace OsPathLib {
inline constexpr std::string_view SYMS[] = {"join","exists","isfile","isdir","dirname","basename","abspath","splitext"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "join" && !a.empty()) {
        Val cur = StrFeature::promote(E, a[0]);
        for (size_t i = 1; i < a.size(); ++i) cur = E.call_c2(&gsl_bridge_path_join, cur, StrFeature::promote(E, a[i]), TY_STR, (i+1==a.size())?ts:-1);
        return cur;
    }
    if (a.empty()) return Val{0, true, 0};
    Val p = StrFeature::promote(E, a[0]);
    if (fn == "exists")   return E.call_c1(&gsl_bridge_path_exists,   p, TY_BOOL, ts, true);
    if (fn == "isfile")   return E.call_c1(&gsl_bridge_path_isfile,   p, TY_BOOL, ts, true);
    if (fn == "isdir")    return E.call_c1(&gsl_bridge_path_isdir,    p, TY_BOOL, ts, true);
    if (fn == "dirname")  return E.call_c1(&gsl_bridge_path_dirname,  p, TY_STR, ts);
    if (fn == "basename") return E.call_c1(&gsl_bridge_path_basename, p, TY_STR, ts);
    if (fn == "abspath")  return E.call_c1(&gsl_bridge_path_abspath,  p, TY_STR, ts);
    if (fn == "splitext") return E.call_c1(&gsl_bridge_path_splitext, p, TY_LIST, ts);
    return Val{0, true, 0};
}
GSL_REG_LIB("os.path", nullptr)
}

namespace OsLib {
inline constexpr std::string_view SYMS[] = {"cpu_count","getpid","getcwd","listdir","makedirs","remove","getenv","exists","sep","name","linesep"};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "sep")     { out = Val{0,true,IrEmitter::pack_str8(ABI_WIN64?"\\":"/"),-1,TY_STR8}; return true; }
    if (s == "name")    { out = Val{0,true,IrEmitter::pack_str8(ABI_WIN64?"nt":"posix"),-1,TY_STR8}; return true; }
    if (s == "linesep") { out = Val{0,true,IrEmitter::pack_str8(ABI_WIN64?"\r\n":"\n"),-1,TY_STR8}; return true; }
    return false;
}

inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "cpu_count") return E.call_c0(&gsl_bridge_os_cpu_count, TY_INT, ts);
    if (fn == "getpid")    return E.call_c0(&gsl_bridge_os_getpid, TY_INT, ts);
    if (fn == "getcwd")    return E.call_c0(&gsl_bridge_os_getcwd, TY_STR, ts);
    if (fn == "listdir")   return E.call_c1(&gsl_bridge_os_listdir, a.empty() ? StrFeature::literal(E, ".") : StrFeature::promote(E, a[0]), TY_LIST, ts);
    if (a.empty()) return Val{0, true, 0};
    Val p = StrFeature::promote(E, a[0]);
    if (fn == "makedirs") return E.call_c1(&gsl_bridge_os_makedirs, p, TY_INT, ts);
    if (fn == "remove")   return E.call_c1(&gsl_bridge_os_remove,   p, TY_INT, ts);
    if (fn == "getenv")   return E.call_c1(&gsl_bridge_os_getenv,   p, TY_STR, ts);
    if (fn == "exists")   return E.call_c1(&gsl_bridge_path_exists, p, TY_BOOL, ts, true);
    return Val{0, true, 0};
}
GSL_REG_LIB("os", nullptr)
}
}