#pragma once
#include "registry.hpp"
#include "../features/list.hpp"
#include "../features/dict_set.hpp"

namespace Geemeth {
extern "C" inline int64_t gsl_bridge_list_deepcopy(int64_t lp) noexcept {
    auto* l = reinterpret_cast<ListObj*>(lp); if (!l) return 0;
    int64_t cp = gsl_bridge_list_copy(lp);
    if (l->elem_type == TY_LIST) {
        auto* cl = reinterpret_cast<ListObj*>(cp);
        for (int64_t i = 0; i < cl->len; ++i) cl->data[i] = gsl_bridge_list_deepcopy(cl->data[i]);
    }
    return cp;
}
namespace CopyLib {
inline constexpr std::string_view SYMS[] = {"copy","deepcopy"};
inline bool get_const(std::string_view, Val&) noexcept { return false; }
inline Val emit_call(IrEmitter& E, std::string_view fn, const std::vector<Val>& a, int ts, bool) {
    if ((fn == "copy" || fn == "deepcopy") && !a.empty()) {
        if (a[0].type == TY_LIST) return E.call_c1(fn == "deepcopy" ? &gsl_bridge_list_deepcopy : &gsl_bridge_list_copy, a[0], TY_LIST, ts);
        if (a[0].type == TY_DICT || a[0].type == TY_SET) return E.call_c1(&gsl_bridge_dict_copy, a[0], a[0].type, ts);
        return a[0];
    }
    return Val{0, true, 0};
}
GSL_REG_LIB("copy", nullptr)
}
}