#pragma once
#include "registry.hpp"
#include "../features/str.hpp"
#include "../features/list.hpp"
#include <regex>

namespace Geemeth {
struct ReObj { bool is_pattern{false}; std::regex re; std::string text; std::vector<std::string> groups; int64_t st{0}, en{0}; };
struct RePool { std::vector<ReObj*> objs; ~RePool() { for (auto* o : objs) delete o; } ReObj* alloc() { auto* o = new ReObj(); objs.push_back(o); return o; } };
inline RePool& re_pool() noexcept { thread_local RePool p; return p; }

inline int64_t re_match_exec(const std::regex& re, std::string_view hay, bool anchored) {
    std::string hs(hay); std::smatch sm;
    if (!(anchored ? std::regex_search(hs, sm, re, std::regex_constants::match_continuous) : std::regex_search(hs, sm, re))) return 0;
    auto* m = re_pool().alloc(); m->st = sm.position(0); m->en = m->st + sm.length(0);
    for (size_t i = 0; i < sm.size(); ++i) m->groups.push_back(sm[i].str());
    return reinterpret_cast<int64_t>(m);
}

extern "C" {
inline int64_t gsl_bridge_re_compile(int64_t pp, int64_t fl) noexcept {
    auto* o = re_pool().alloc(); o->is_pattern = true; o->text = std::string(sv_from_str(pp));
    auto f = std::regex_constants::ECMAScript; if (fl & 2) f |= std::regex_constants::icase;
    o->re = std::regex(o->text, f); return reinterpret_cast<int64_t>(o);
}
inline int64_t gsl_bridge_re_search(int64_t pp, int64_t sp) noexcept { return re_match_exec(std::regex(std::string(sv_from_str(pp))), sv_from_str(sp), false); }
inline int64_t gsl_bridge_re_match(int64_t pp, int64_t sp) noexcept  { return re_match_exec(std::regex(std::string(sv_from_str(pp))), sv_from_str(sp), true); }
inline int64_t gsl_bridge_re_findall(int64_t pp, int64_t sp) noexcept {
    std::regex re{std::string(sv_from_str(pp))}; std::string h(sv_from_str(sp)); ListBuilder lb;
    for (std::sregex_iterator it(h.begin(), h.end(), re), en; it != en; ++it) {
        std::string g = ((*it).size() > 1) ? (*it)[1].str() : (*it)[0].str();
        lb.push(alloc_str_bytes(g.data(), static_cast<int64_t>(g.size())));
    }
    return lb.finish(TY_STR);
}
inline int64_t gsl_bridge_re_sub(int64_t pp, int64_t rp, int64_t sp) noexcept {
    std::string res = std::regex_replace(std::string(sv_from_str(sp)), std::regex(std::string(sv_from_str(pp))), std::string(sv_from_str(rp)));
    return alloc_str_bytes(res.data(), static_cast<int64_t>(res.size()));
}
inline int64_t gsl_bridge_re_split(int64_t pp, int64_t sp) noexcept {
    std::regex re{std::string(sv_from_str(pp))}; std::string h(sv_from_str(sp)); ListBuilder lb;
    for (std::sregex_token_iterator it(h.begin(), h.end(), re, -1), en; it != en; ++it) {
        std::string s = it->str(); lb.push(alloc_str_bytes(s.data(), static_cast<int64_t>(s.size())));
    }
    return lb.finish(TY_STR);
}
inline int64_t gsl_bridge_re_group(int64_t mp, int64_t idx) noexcept {
    auto* m = reinterpret_cast<ReObj*>(mp);
    if (!m || idx < 0 || static_cast<size_t>(idx) >= m->groups.size()) return alloc_str_bytes("", 0);
    const auto& s = m->groups[static_cast<size_t>(idx)]; return alloc_str_bytes(s.data(), static_cast<int64_t>(s.size()));
}
inline int64_t gsl_bridge_re_start(int64_t mp) noexcept { auto* m = reinterpret_cast<ReObj*>(mp); return m ? m->st : 0; }
inline int64_t gsl_bridge_re_end(int64_t mp) noexcept   { auto* m = reinterpret_cast<ReObj*>(mp); return m ? m->en : 0; }
inline int64_t gsl_bridge_re_span(int64_t mp) noexcept  { auto* m = reinterpret_cast<ReObj*>(mp); int64_t* pr = new int64_t[8](); if (m) { pr[0]=m->st; pr[1]=m->en; } return reinterpret_cast<int64_t>(list_alloc().alloc_list(2, 8, pr, TY_INT, 1)); }
inline int64_t gsl_bridge_re_pat_exec(int64_t pp, int64_t sp, int64_t anch) noexcept { auto* o = reinterpret_cast<ReObj*>(pp); return o ? re_match_exec(o->re, sv_from_str(sp), anch != 0) : 0; }
}

namespace ReFeature {
inline Val method(IrEmitter& E, Val obj, std::string_view mname, const std::vector<Val>& args, int ts = -1) {
    if (mname == "group") return E.call_c2(&gsl_bridge_re_group, obj, args.empty() ? Val{0,true,0} : args[0], TY_STR, ts);
    if (mname == "start") return E.call_c1(&gsl_bridge_re_start, obj, TY_INT, ts);
    if (mname == "end")   return E.call_c1(&gsl_bridge_re_end,   obj, TY_INT, ts);
    if (mname == "span")  return E.call_c1(&gsl_bridge_re_span,  obj, TY_LIST, ts);
    if ((mname == "search" || mname == "match") && !args.empty())
        return E.call_c3(&gsl_bridge_re_pat_exec, obj, StrFeature::promote(E, args[0]), Val{0,true,mname=="match"?1:0}, TY_RE_MATCH, ts);
    return Val{0, true, 0};
}
}
namespace ReLib {
inline constexpr std::string_view SYMS[] = {"compile","search","match","findall","sub","split","IGNORECASE","I","MULTILINE","M","DOTALL","S"};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "IGNORECASE" || s == "I") { out = Val{0,true,2,-1,TY_INT}; return true; }
    if (s == "MULTILINE"  || s == "M") { out = Val{0,true,8,-1,TY_INT}; return true; }
    if (s == "DOTALL"     || s == "S") { out = Val{0,true,16,-1,TY_INT}; return true; }
    return false;
}
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "compile" && !a.empty())   return E.call_c2(&gsl_bridge_re_compile, StrFeature::promote(E, a[0]), a.size()>=2?a[1]:Val{0,true,0}, TY_RE_MATCH, ts);
    if (fn == "search"  && a.size()>=2)  return E.call_c2(&gsl_bridge_re_search,  StrFeature::promote(E, a[0]), StrFeature::promote(E, a[1]), TY_RE_MATCH, ts);
    if (fn == "match"   && a.size()>=2)  return E.call_c2(&gsl_bridge_re_match,   StrFeature::promote(E, a[0]), StrFeature::promote(E, a[1]), TY_RE_MATCH, ts);
    if (fn == "findall" && a.size()>=2)  return E.call_c2(&gsl_bridge_re_findall, StrFeature::promote(E, a[0]), StrFeature::promote(E, a[1]), TY_LIST, ts);
    if (fn == "split"   && a.size()>=2)  return E.call_c2(&gsl_bridge_re_split,   StrFeature::promote(E, a[0]), StrFeature::promote(E, a[1]), TY_LIST, ts);
    if (fn == "sub"     && a.size()>=3)  return E.call_c3(&gsl_bridge_re_sub, StrFeature::promote(E, a[0]), StrFeature::promote(E, a[1]), StrFeature::promote(E, a[2]), TY_STR, ts);
    return Val{0, true, 0};
}
GSL_REG_LIB("re", nullptr)
}
}