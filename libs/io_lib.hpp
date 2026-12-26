#pragma once
#include "registry.hpp"
#include "../features/file_io.hpp"

namespace Geemeth {
extern "C" inline int64_t gsl_bridge_io_stringio(int64_t init_ptr, int64_t has_init) noexcept {
    auto* h = file_pool().create(nullptr); h->closed = false; h->is_mem = true;
    if (has_init && init_ptr) h->mem = std::string(sv_from_str(init_ptr));
    return reinterpret_cast<int64_t>(h);
}
namespace IoLib {
inline constexpr std::string_view SYMS[] = {"StringIO","BytesIO"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if (fn == "StringIO" || fn == "BytesIO")
        return E.call_c2(&gsl_bridge_io_stringio, a.empty() ? Val{0,true,0} : StrFeature::promote(E, a[0]), Val{0,true,a.empty()?0:1}, TY_FILE, ts);
    return Val{0, true, 0};
}
GSL_REG_LIB("io", nullptr)
}
}