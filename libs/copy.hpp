#pragma once
#include "registry.hpp"
#include "../features/list.hpp"
#include "../features/dict.hpp"

namespace Geemeth {
namespace CopyLib {
inline constexpr std::string_view SYMS[] = {"copy","deepcopy"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if ((fn == "copy" || fn == "deepcopy") && !a.empty()) {
        if (a[0].type == TY_LIST) return E.call_c1(&gsl_bridge_list_copy, a[0], TY_LIST, ts);
        if (a[0].type == TY_DICT || a[0].type == TY_SET) return E.call_c1(&gsl_bridge_dict_copy, a[0], a[0].type, ts);
        return a[0];
    }
    return Val{0, true, 0};
}
inline const bool REG = NativeLibRegistry::reg({"copy", SYMS, sizeof(SYMS)/sizeof(SYMS[0]), &get_const, &emit_call});
}
}