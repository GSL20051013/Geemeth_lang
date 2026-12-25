// === libs/random.hpp ===
#pragma once
#include "registry.hpp"

namespace Geemeth {
inline uint64_t& rng_state() noexcept { thread_local uint64_t s = 0x9e3779b97f4a7c15ULL ^ static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id())); return s; }
GSL_INLINE uint64_t next_rand_u64() noexcept { uint64_t& x = rng_state(); x ^= x >> 12; x ^= x << 25; x ^= x >> 27; return x * 0x2545F4914F6CDD1DULL; }
extern "C" {
inline void gsl_bridge_rand_seed(int64_t s) noexcept { rng_state() = s ? static_cast<uint64_t>(s) : 0x9e3779b97f4a7c15ULL; }
inline int64_t gsl_bridge_rand_f64() noexcept { return std::bit_cast<int64_t>(static_cast<double>(next_rand_u64() >> 11) * (1.0 / 9007199254740992.0)); }
inline int64_t gsl_bridge_rand_uniform(int64_t ab, int64_t bb) noexcept { double a = std::bit_cast<double>(ab), b = std::bit_cast<double>(bb); return std::bit_cast<int64_t>(a + (b - a) * (static_cast<double>(next_rand_u64() >> 11) * (1.0 / 9007199254740992.0))); }
inline int64_t gsl_bridge_randint(int64_t a, int64_t b) noexcept { return b <= a ? a : a + static_cast<int64_t>(next_rand_u64() % (static_cast<uint64_t>(b - a) + 1ULL)); }
inline int64_t gsl_bridge_randrange(int64_t a, int64_t b) noexcept { return b <= a ? a : a + static_cast<int64_t>(next_rand_u64() % static_cast<uint64_t>(b - a)); }
inline int64_t gsl_bridge_rand_choice(int64_t lp) noexcept { auto* l = reinterpret_cast<ListObj*>(lp); return (!l || l->len <= 0) ? 0 : l->data[next_rand_u64() % static_cast<uint64_t>(l->len)]; }
inline int64_t gsl_bridge_rand_shuffle(int64_t lp) noexcept { auto* l = reinterpret_cast<ListObj*>(lp); if (l && l->len > 1) for (int64_t i = l->len - 1; i > 0; --i) std::swap(l->data[i], l->data[next_rand_u64() % static_cast<uint64_t>(i + 1)]); return 0; }
}
namespace RandomLib {
inline constexpr std::string_view SYMS[] = {"random","uniform","randint","randrange","seed","choice","shuffle"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool tx) {
    if (fn == "random") return E.call_f0(&gsl_bridge_rand_f64, ts, tx);
    if (fn == "uniform" && a.size() >= 2) return E.call_f2(&gsl_bridge_rand_uniform, a[0], a[1], ts, tx);
    if (fn == "randint" && a.size() >= 2) return E.call_c2(&gsl_bridge_randint, a[0], a[1], TY_INT, ts);
    if (fn == "randrange") {
        if (a.size() == 1) return E.call_c2(&gsl_bridge_randrange, Val{0,true,0}, a[0], TY_INT, ts);
        if (a.size() >= 2) return E.call_c2(&gsl_bridge_randrange, a[0], a[1], TY_INT, ts);
    }
    if (fn == "choice" && !a.empty()) return E.call_c1(&gsl_bridge_rand_choice, a[0], TY_INT, ts);
    if (fn == "shuffle" && !a.empty()) { E.call_c1(&gsl_bridge_rand_shuffle, a[0], TY_NONE); return Val{0,true,0,-1,TY_NONE,true}; }
    if (fn == "seed" && !a.empty()) return E.call_v1(&gsl_bridge_rand_seed, a[0]);
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"random", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
}