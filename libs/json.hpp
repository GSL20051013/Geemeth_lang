#pragma once
#include "registry.hpp"
#include "../features/str.hpp"
#include "../features/list.hpp"
#include "../features/dict_set.hpp"

namespace Geemeth {
namespace JsonImpl {
    struct Parser {
        const char* p; const char* end;
        void ws() noexcept { while (p < end && (*p==' '||*p=='\t'||*p=='\r'||*p=='\n')) ++p; }
        std::string parse_str() {
            std::string s; if (p >= end || *p != '"') return s; ++p;
            while (p < end && *p != '"') {
                char c = *p++;
                if (c == '\\' && p < end) {
                    char e = *p++;
                    s.push_back(e=='n'?'\n':e=='t'?'\t':e=='r'?'\r':e=='b'?'\b':e=='f'?'\f':e);
                } else s.push_back(c);
            }
            if (p < end && *p == '"') ++p;
            return s;
        }
        int64_t parse_val(ValType* out_ty = nullptr) {
            ws(); if (p >= end) { if (out_ty) *out_ty = TY_NONE; return 0; }
            char c = *p;
            if (c == '"') { std::string s = parse_str(); if (out_ty) *out_ty = TY_STR; return alloc_str_bytes(s.data(), static_cast<int64_t>(s.size())); }
            if (c == '{') {
                ++p; auto* m = dict_alloc().alloc_map(true); ws(); ValType vt0 = TY_INT; bool first_v = true, same_v = true;
                while (p < end && *p != '}') {
                    ws(); std::string k = parse_str(); int64_t ks = alloc_str_bytes(k.data(), static_cast<int64_t>(k.size()));
                    ws(); if (p < end && *p == ':') ++p;
                    ValType vty = TY_INT; int64_t v = parse_val(&vty);
                    if (first_v) { vt0 = vty; first_v = false; } else if (vty != vt0) same_v = false;
                    m->set(static_cast<uint64_t>(ks), static_cast<uint64_t>(v));
                    ws(); if (p < end && *p == ',') ++p;
                }
                if (p < end && *p == '}') ++p;
                if (!first_v && same_v) m->val_type = vt0;
                if (out_ty) *out_ty = TY_DICT; return reinterpret_cast<int64_t>(m);
            }
            if (c == '[') {
                ++p; ListBuilder lb(8); ValType et = TY_INT; bool mixed = false; ws();
                while (p < end && *p != ']') {
                    ValType vt = TY_INT; int64_t v = parse_val(&vt);
                    if (!lb.len) et = vt; else if (vt != et) mixed = true;
                    lb.push(v); ws(); if (p < end && *p == ',') ++p;
                }
                if (p < end && *p == ']') ++p;
                if (out_ty) *out_ty = TY_LIST; return lb.finish(mixed ? TY_INT : et);
            }
            if (c == 't' && end - p >= 4 && !std::memcmp(p, "true", 4))  { p += 4; if (out_ty) *out_ty = TY_BOOL; return 1; }
            if (c == 'f' && end - p >= 5 && !std::memcmp(p, "false", 5)) { p += 5; if (out_ty) *out_ty = TY_BOOL; return 0; }
            if (c == 'n' && end - p >= 4 && !std::memcmp(p, "null", 4))  { p += 4; if (out_ty) *out_ty = TY_NONE; return 0; }
            const char* st = p; bool flt = false; if (*p == '-') ++p;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
            if (p < end && (*p == '.' || *p == 'e' || *p == 'E')) {
                flt = true; if (*p == '.') { ++p; while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p; }
                if (p < end && (*p == 'e' || *p == 'E')) { ++p; if (p < end && (*p=='+'||*p=='-')) ++p; while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p; }
            }
            if (flt) { char b[64]; size_t n = std::min<size_t>(p - st, 63); std::memcpy(b, st, n); b[n] = '\0'; if (out_ty) *out_ty = TY_FLOAT; return std::bit_cast<int64_t>(std::strtod(b, nullptr)); }
            int64_t iv = 0; std::from_chars(st, p, iv); if (out_ty) *out_ty = TY_INT; return iv;
        }
    };
    inline void dump_val(std::string& out, int64_t v, int64_t vt) {
        if (vt == TY_NONE) { out.append("null"); return; }
        if (vt == TY_BOOL) { out.append(v ? "true" : "false"); return; }
        if (vt == TY_FLOAT) { StrSink s; s.write_f64(std::bit_cast<double>(v)); out.append(s.out); return; }
        if (vt == TY_STR || vt == TY_STR8) {
            std::string_view sv = (vt == TY_STR) ? sv_from_str(v) : std::string_view(reinterpret_cast<const char*>(&v), str8_len(static_cast<uint64_t>(v)));
            out.push_back('"');
            for (char c : sv) { if (c=='"'||c=='\\') { out.push_back('\\'); out.push_back(c); } else if (c=='\n') out.append("\\n"); else if (c=='\t') out.append("\\t"); else out.push_back(c); }
            out.push_back('"'); return;
        }
        if (vt == TY_LIST) {
            auto* l = reinterpret_cast<ListObj*>(v); out.push_back('[');
            if (l) for (int64_t i = 0; i < l->len; ++i) { if (i > 0) out.append(", "); dump_val(out, l->data[i], l->elem_type); }
            out.push_back(']'); return;
        }
        if (vt == TY_DICT) {
            auto* m = reinterpret_cast<FlatMap*>(v); out.push_back('{'); bool first = true;
            if (m) m->for_each([&](uint64_t k, uint64_t val) {
                if (!first) out.append(", "); first = false;
                if (m->str_keys) dump_val(out, static_cast<int64_t>(k), TY_STR);
                else { out.push_back('"'); StrSink s; s.write_i64(static_cast<int64_t>(k)); out.append(s.out); out.push_back('"'); }
                out.append(": "); dump_val(out, static_cast<int64_t>(val), m->val_type);
            });
            out.push_back('}'); return;
        }
        StrSink s; s.write_i64(v); out.append(s.out);
    }
}
extern "C" {
inline int64_t gsl_bridge_json_loads(int64_t sp) noexcept { auto s = sv_from_str(sp); JsonImpl::Parser P{s.data(), s.data() + s.size()}; return P.parse_val(); }
inline int64_t gsl_bridge_json_dumps(int64_t val, int64_t vt) noexcept { std::string out; JsonImpl::dump_val(out, val, vt); return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size())); }
}
namespace JsonLib {
inline constexpr std::string_view SYMS[] = {"loads","dumps"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "loads" && !a.empty()) return E.call_c1(&gsl_bridge_json_loads, StrFeature::promote(E, a[0]), TY_DICT, ts);
    if (fn == "dumps" && !a.empty()) return E.call_c2(&gsl_bridge_json_dumps, a[0], Val{0,true,static_cast<int64_t>(a[0].type)}, TY_STR, ts);
    return Val{0, true, 0};
}
GSL_REG_LIB("json", nullptr)
}
}