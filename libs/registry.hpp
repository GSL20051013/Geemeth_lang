#pragma once
#include "../jit/ctx.hpp"

namespace Geemeth {

struct NativeLibDef {
    std::string_view        name;
    const std::string_view* syms;
    size_t                  sym_count;
    bool (*get_const)(std::string_view sym, Val& out);
    Val  (*emit_call)(IrEmitter& E, std::string_view fn, const std::vector<Val>& args, int ts, bool tx);
    bool (*emit_prop)(IrEmitter& E, std::string_view sym, int ts, Val& out){nullptr};
};

class NativeLibRegistry {
    static inline std::vector<NativeLibDef>& libs() { static std::vector<NativeLibDef> v; return v; }
public:
    static bool reg(NativeLibDef d) { for (const auto& e : libs()) if (e.name == d.name) return false; libs().push_back(d); return true; }
    static const NativeLibDef* find(std::string_view n) noexcept { for (const auto& e : libs()) if (e.name == n) return &e; return nullptr; }
};

} // namespace Geemeth