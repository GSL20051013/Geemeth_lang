#pragma once
#include "registry.hpp"
#include "../features/str.hpp"
#include "../features/list.hpp"
#include "../features/dict.hpp"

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
                    if (e=='n') s.push_back('\n'); else if (e=='t') s.push_back('\t'); else if (e=='r') s.push_back('\r');
                    else if (e=='b') s.push_back('\b'); else if (e=='f') s.push_back('\f'); else s.push_back(e);
                } else s.push_back(c);
            }
            if (p < end && *p == '"') ++p;
            return s;
        }
        int64_t parse_val(ValType* out_ty = nullptr) {
            ws(); if (p >= end) { if (out_ty) *out_ty = TY_NONE; return 0; }
            char c = *p;
            if (c == '"') {
                std::string s = parse_str();
                if (out_ty) *out_ty = TY_STR;
                return alloc_str_bytes(s.data(), static_cast<int64_t>(s.size()));
            }
            if (c == '{') {
                ++p; auto* m = dict_alloc().alloc_map(true); ws();
                while (p < end && *p != '}') {
                    ws(); std::string k = parse_str();
                    int64_t ks = alloc_str_bytes(k.data(), static_cast<int64_t>(k.size()));
                    ws(); if (p < end && *p == ':') ++p;
                    int64_t v = parse_val();
                    m->set(static_cast<uint64_t>(ks), static_cast<uint64_t>(v));
                    ws(); if (p < end && *p == ',') ++p;
                }
                if (p < end && *p == '}') ++p;
                if (out_ty) *out_ty = TY_DICT;
                return reinterpret_cast<int64_t>(m);
            }
            if (c == '[') {
                ++p; std::vector<int64_t> els; ValType et = TY_INT; bool mixed = false; ws();
                while (p < end && *p != ']') {
                    ValType vt = TY_INT; int64_t v = parse_val(&vt);
                    if (els.empty()) et = vt; else if (vt != et) mixed = true;
                    els.push_back(v); ws(); if (p < end && *p == ',') ++p;
                }
                if (p < end && *p == ']') ++p;
                int64_t n = static_cast<int64_t>(els.size()), cap = std::max<int64_t>(8, n);
                int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
                if (n > 0) std::memcpy(buf, els.data(), static_cast<size_t>(n) * 8);
                if (out_ty) *out_ty = TY_LIST;
                return reinterpret_cast<int64_t>(list_alloc().alloc_list(n, cap, buf, mixed ? TY_INT : et));
            }
            if (c == 't' && end - p >= 4 && !std::memcmp(p, "true", 4))  { p += 4; if (out_ty) *out_ty = TY_BOOL; return 1; }
            if (c == 'f' && end - p >= 5 && !std::memcmp(p, "false", 5)) { p += 5; if (out_ty) *out_ty = TY_BOOL; return 0; }
            if (c == 'n' && end - p >= 4 && !std::memcmp(p, "null", 4))  { p += 4; if (out_ty) *out_ty = TY_NONE; return 0; }
            const char* st = p; bool flt = false;
            if (*p == '-') ++p;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
            if (p < end && (*p == '.' || *p == 'e' || *p == 'E')) {
                flt = true; if (*p == '.') { ++p; while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p; }
                if (p < end && (*p == 'e' || *p == 'E')) { ++p; if (p < end && (*p=='+'||*p=='-')) ++p; while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p; }
            }
            if (flt) {
                char b[64]; size_t n = std::min<size_t>(p - st, 63); std::memcpy(b, st, n); b[n] = '\0';
                if (out_ty) *out_ty = TY_FLOAT; return std::bit_cast<int64_t>(std::strtod(b, nullptr));
            }
            int64_t iv = 0; std::from_chars(st, p, iv);
            if (out_ty) *out_ty = TY_INT; return iv;
        }
    };
    inline void dump_val(std::string& out, int64_t v, int64_t vt) {
        if (vt == TY_NONE) { out.append("null"); return; }
        if (vt == TY_BOOL) { out.append(v ? "true" : "false"); return; }
        if (vt == TY_FLOAT) { char b[48]; auto [p,_] = std::to_chars(b, b+48, std::bit_cast<double>(v)); out.append(b, p); return; }
        if (vt == TY_STR || vt == TY_STR8) {
            std::string_view sv = (vt == TY_STR) ? sv_from_str(v)
                : std::string_view(reinterpret_cast<const char*>(&v), static_cast<size_t>(gsl_bridge_len_str8(static_cast<uint64_t>(v))));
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
                else { out.push_back('"'); char b[24]; auto [p,_] = std::to_chars(b, b+24, static_cast<int64_t>(k)); out.append(b, p); out.push_back('"'); }
                out.append(": "); dump_val(out, static_cast<int64_t>(val), TY_INT);
            });
            out.push_back('}'); return;
        }
        char b[24]; auto [p,_] = std::to_chars(b, b+24, v); out.append(b, p);
    }
}

extern "C" {
inline int64_t gsl_bridge_json_loads(int64_t sp) noexcept {
    auto s = sv_from_str(sp); JsonImpl::Parser P{s.data(), s.data() + s.size()};
    return P.parse_val();
}
inline int64_t gsl_bridge_json_dumps(int64_t val, int64_t vt) noexcept {
    std::string out; JsonImpl::dump_val(out, val, vt);
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
}

namespace JsonLib {
inline constexpr std::string_view SYMS[] = {"loads","dumps"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "loads" && !a.empty()) {
        // Note: if the top-level JSON string starts with '{', treat as TY_DICT; '[' -> TY_LIST; '"' -> TY_STR
        ValType rt = TY_DICT;
        return E.call_c1(&gsl_bridge_json_loads, StrFeature::promote(E, a[0]), rt, ts);
    }
    if (fn == "dumps" && !a.empty()) {
        return E.call_c2(&gsl_bridge_json_dumps, a[0], Val{0, true, static_cast<int64_t>(a[0].type)}, TY_STR, ts);
    }
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"json", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
} // namespace Geemeth