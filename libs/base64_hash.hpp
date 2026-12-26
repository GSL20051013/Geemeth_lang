#pragma once
#include "registry.hpp"
#include "../features/str.hpp"

namespace Geemeth {

namespace CryptoImpl {
inline int64_t b64_enc(std::string_view in) noexcept {
    static constexpr char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out; out.reserve(((in.size() + 2) / 3) * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        uint32_t b = static_cast<uint8_t>(in[i]) << 16;
        if (i + 1 < in.size()) b |= static_cast<uint8_t>(in[i + 1]) << 8;
        if (i + 2 < in.size()) b |= static_cast<uint8_t>(in[i + 2]);
        out.push_back(T[(b >> 18) & 63]); out.push_back(T[(b >> 12) & 63]);
        out.push_back(i + 1 < in.size() ? T[(b >> 6) & 63] : '=');
        out.push_back(i + 2 < in.size() ? T[b & 63] : '=');
    }
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline int64_t b64_dec(std::string_view in) noexcept {
    auto val = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52; if (c == '+') return 62; if (c == '/') return 63; return -1;
    };
    std::string out; uint32_t acc = 0; int bits = -8;
    for (unsigned char c : in) {
        int d = val(c); if (d < 0) { if (c == '=') break; continue; }
        acc = (acc << 6) | static_cast<uint32_t>(d); bits += 6;
        if (bits >= 0) { out.push_back(static_cast<char>((acc >> bits) & 0xFF)); bits -= 8; }
    }
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline int64_t sha256_hex(std::string_view in) noexcept {
    static constexpr uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t H[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::vector<uint8_t> msg(in.begin(), in.end());
    uint64_t bitlen = static_cast<uint64_t>(in.size()) * 8ULL;
    msg.push_back(0x80); while ((msg.size() % 64) != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitlen >> (i * 8)) & 0xFF));
    auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t(msg[off+i*4])<<24)|(uint32_t(msg[off+i*4+1])<<16)|(uint32_t(msg[off+i*4+2])<<8)|msg[off+i*4+3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3);
            uint32_t s1 = rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=H[0],b=H[1],c=H[2],d=H[3],e=H[4],f=H[5],g=H[6],h=H[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e,6)^rotr(e,11)^rotr(e,25), ch = (e&f)^((~e)&g), t1 = h+S1+ch+K[i]+w[i];
            uint32_t S0 = rotr(a,2)^rotr(a,13)^rotr(a,22), maj = (a&b)^(a&c)^(b&c), t2 = S0+maj;
            h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        H[0]+=a; H[1]+=b; H[2]+=c; H[3]+=d; H[4]+=e; H[5]+=f; H[6]+=g; H[7]+=h;
    }
    static constexpr char HEX[] = "0123456789abcdef";
    char out[64];
    for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j) out[i*8 + j] = HEX[(H[i] >> ((7 - j) * 4)) & 0xF];
    return alloc_str_bytes(out, 64);
}
}

extern "C" {
inline int64_t gsl_bridge_b64_encode(int64_t sp) noexcept { return CryptoImpl::b64_enc(sv_from_str(sp)); }
inline int64_t gsl_bridge_b64_decode(int64_t sp) noexcept { return CryptoImpl::b64_dec(sv_from_str(sp)); }
inline int64_t gsl_bridge_sha256(int64_t sp)     noexcept { return CryptoImpl::sha256_hex(sv_from_str(sp)); }
}

namespace Base64Lib {
inline constexpr std::string_view SYMS[] = {"b64encode","b64decode","urlsafe_b64encode","urlsafe_b64decode"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if ((fn == "b64encode" || fn == "urlsafe_b64encode") && !a.empty()) return E.call_c1(&gsl_bridge_b64_encode, StrFeature::promote(E, a[0]), TY_STR, ts);
    if ((fn == "b64decode" || fn == "urlsafe_b64decode") && !a.empty()) return E.call_c1(&gsl_bridge_b64_decode, StrFeature::promote(E, a[0]), TY_STR, ts);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"base64", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}

namespace HashlibLib {
inline constexpr std::string_view SYMS[] = {"sha256"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "sha256") return E.call_c1(&gsl_bridge_sha256, a.empty() ? StrFeature::literal(E, "") : StrFeature::promote(E, a[0]), TY_STR, ts);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"hashlib", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
} // namespace Geemeth